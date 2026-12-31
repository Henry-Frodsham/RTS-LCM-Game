// Copyright (c) 2025 Henry Frodsham
#include "instance/instanceOverseer.h"

#include <memory>
#include <utility>
#include <vector>

#include "core/GameErrorManifest.h"
#include "engine/render/CameraEvent.h"
#include "sim/SimulationLinks.h"

InstanceOverseer::InstanceOverseer(InputListener* ParentListener,
                                   ECSHelper* Interactor, EventBus* AppBus,
                                   EventQueue* AppInbox,
                                   BS::thread_pool<>* Workers)
    : InstanceThreadPool(Workers),
      MainInbox(AppInbox),
      Factory(Interactor),
      DeviceListener(ParentListener) {
  // the only things that reach the overseer from another thread: an instance
  // asking for its camera to move, which only the main thread may hand on
  AppBus->Subscribe<UpstreamOrbitViewport2DEvent>(std::bind(
      &InstanceOverseer::MoveViewport2DOrbit, this, std::placeholders::_1));
  AppBus->Subscribe<ChangeOrbitDepthEvent>(std::bind(
      &InstanceOverseer::ChangeOrbitDepth, this, std::placeholders::_1));
}

// a config file has been rewritten, and the instances that read it are all off
// on their own threads. every one of them is told, because an instance is the
// only thing that knows whether a given file is one it reads - the overseer
// would have to know what each of them keeps to decide that for them
//
// the overseer is on the main thread, so the app calls this directly.
// forwarding rather than calling: LocalQueue is drained inside the instance's
// own Run, so the reload lands on the thread that owns the values it replaces
void InstanceOverseer::ForwardConfigChange(ConfigAppliedEvent Event) {
  for (const auto& Instance : GameInstances) {
    Instance->LocalQueue->Enqueue(Event);
  }
}

void InstanceOverseer::RegisterNewInstance(Seat* NewSeat) {
  InputDevice* Device = NewSeat ? NewSeat->Device.get() : nullptr;
  if (!Device) {
    InstanceReporter.Report(
        ErrorDetail::CreateError(GameErrorCode::INSTANCE_REQUEST_NO_DEVICE));
    return;
  }
  RenderSystem& RS = RenderSystem::GetInstance();

  ViewPortController* VP = nullptr;
  // KBM should always have control of the main viewport for text prompts etc
  // if the new device isnt the kbm then just make a new one
  if (Device->InputType == InputDeviceType::KBM) {
    VP = RS.GetPrimaryViewport();
  } else {
    VP = RS.CreateViewPort();
  }
  std::vector<float> RelativeVPDimensions = VP->GetViewPortDimensions();
  const WindowDescription WindowInfo = RS.GetPrimaryWindowInformation();
  float TotalWindowWidth = static_cast<float>(WindowInfo.Width);
  float TotalWindowHeight = static_cast<float>(WindowInfo.Height);

  float ViewPortWidth = TotalWindowWidth * RelativeVPDimensions[2];
  float ViewPortHeight = TotalWindowHeight * RelativeVPDimensions[3];

  // the instance is numbered by its seat's local number, which the overlay and
  // config names built from it assume. its player id comes at game start
  const int PlayerId = NewSeat->Index + 1;
  auto Translator = std::make_unique<InputTranslator>(
      Device, ViewPortWidth, ViewPortHeight, PlayerId,
      RS.GetRenderWindowDimensions());
  auto InstancePlayer = std::make_unique<Player>(PlayerId);
  auto Wheel = std::make_unique<InteractionWheel>(
      Translator.get(), PlayerId, Factory, InstancePlayer.get());
  auto Overlay = std::make_unique<PlayerUI>(
      InstancePlayer.get(), PlayerId,
      Factory ? Factory->CommandQueue.get() : nullptr);
  GameInstance* NewInstance =
      GameInstances
          .emplace_back(std::make_unique<GameInstance>(
              &InstanceReporter, MainInbox, Device, std::move(InstancePlayer),
              std::move(Translator), std::move(Wheel), std::move(Overlay),
              PlayerId))
          .get();
  // the seat's input goes to the instance's one inbox, which hands it to the
  // translator on the instance's own thread
  NewSeat->Inbox = NewInstance->LocalQueue.get();

  InstanceViewports.emplace(NewInstance, VP);

  // the same number the translator, wheel and player were given above - the
  // viewport needs it too so per player screen space UI drawn over it can
  // name its overlay after the right player
  VP->RegisterControllingDevice(Device, PlayerId);

  // the render side sends the instance its camera each frame, and the
  // simulation its selection results and production once it has a player
  // id, all on its one inbox
  VP->SendCameraTo(NewInstance->LocalQueue.get());
  if (FirstPlayerId) {
    AssignPlayerId(NewInstance);
  }
}

void InstanceOverseer::AssignPlayerIds(int First) {
  if (FirstPlayerId) {
    return;
  }
  FirstPlayerId = First;
  for (const auto& Instance : GameInstances) {
    AssignPlayerId(Instance.get());
  }
}

void InstanceOverseer::ForgetPlayerIds() {
  FirstPlayerId.reset();
  for (const auto& Instance : GameInstances) {
    if (ViewPortController* VP = ViewportOf(Instance.get())) {
      VP->SetViewerPlayerId(Instance->InstanceNumber);
    }
  }
}

void InstanceOverseer::AssignPlayerId(GameInstance* Instance) {
  const int PlayerId = *FirstPlayerId + Instance->InstanceNumber - 1;
  Instance->LocalQueue->Enqueue(AssignPlayerIdEvent{PlayerId});
  if (ViewPortController* VP = ViewportOf(Instance)) {
    VP->SetViewerPlayerId(PlayerId);
  }
  Factory->LinkInbox->Enqueue(
      RegisterPlayerInboxEvent(PlayerId, Instance->LocalQueue.get()));
}

const std::vector<std::unique_ptr<GameInstance>>&
InstanceOverseer::GetInstances() const {
  return GameInstances;
}

void InstanceOverseer::RecalculateViewPortSizes() {
  for (auto Pair : InstanceViewports) {
    std::vector<int> Actual = Pair.second->GetActualDimensions();
    Pair.first->LocalQueue->Enqueue(ResizedViewPortEvent(
        static_cast<float>(Actual[0]), static_cast<float>(Actual[1])));
  }
}

void InstanceOverseer::ReviseAndUpdate(float DeltaTime) {
  std::vector<Seat*> NewSeats = DeviceListener->TakeNewSeats();

  std::vector<std::future<void>> Futures;
  Futures.reserve(GameInstances.size());

  for (const auto& Instance : GameInstances) {
    GameInstance* Running = Instance.get();
    Futures.push_back(InstanceThreadPool->submit_task(
        [Running, DeltaTime]() { Running->Run(DeltaTime); }));
  }

  for (auto& Future : Futures) {
    Future.wait();
  }

  // a seat taken since the last frame gets its instance now, after this
  // frame's instances have run, so it runs for the first time next frame
  for (Seat* NewSeat : NewSeats) {
    RegisterNewInstance(NewSeat);
  }
  // a new viewport shrinks the others, so every instance hears its new size
  if (!NewSeats.empty()) {
    RecalculateViewPortSizes();
  }
}

ViewPortController* InstanceOverseer::ViewportOf(GameInstance* Instance) {
  const auto Found = InstanceViewports.find(Instance);
  if (Found == InstanceViewports.end()) {
    InstanceReporter.Report(ErrorDetail::CreateError(
        GameErrorCode::BAD_VIEWPORT_CONTROL_REQUEST,
        "a game instance was not associated with any viewport to be "
        "controlled"));
    return nullptr;
  }
  return Found->second;
}

void InstanceOverseer::MoveViewport2DOrbit(UpstreamOrbitViewport2DEvent Event) {
  RenderSystem& RS = RenderSystem::GetInstance();
  ViewPortController* ViewPortToMove = ViewportOf(Event.InstanceRequesting);
  if (ViewPortToMove == nullptr) {
    return;
  }

  RS.RenderQueue->Enqueue(
      ChangeCameraOrbitAngleEvent(Event.RelativeMotion, ViewPortToMove));
}

void InstanceOverseer::ChangeOrbitDepth(ChangeOrbitDepthEvent Event) {
  RenderSystem& RS = RenderSystem::GetInstance();
  ViewPortController* ViewPortToMove = ViewportOf(Event.InstanceRequesting);
  if (ViewPortToMove == nullptr) {
    return;
  }

  RS.RenderQueue->Enqueue(
      ChangeCameraOrbitDepthEvent(Event.WheelDelta, ViewPortToMove));
}
