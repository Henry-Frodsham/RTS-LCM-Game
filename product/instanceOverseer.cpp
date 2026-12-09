// Copyright (c) 2025 Henry Frodsham
#include "instanceOverseer.h"

#include <vector>
InstanceOverseer::InstanceOverseer(InputListener* ParentListener,
                                   ECSHelper* Interactor, EventBus* AppBus,
                                   EventQueue* AppInbox)
    : DeviceListener(ParentListener),
      InstanceThreadPool(std::thread::hardware_concurrency()),
      MainInbox(AppInbox),
      Factory(Interactor) {
  InstanceReporter = new ErrorReporter();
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
  for (GameInstance* Instance : GameInstances) {
    Instance->LocalQueue->Enqueue(Event);
  }
}

void InstanceOverseer::RegisterNewInstance(Seat* NewSeat) {
  InputDevice* Device = NewSeat ? NewSeat->Device.get() : nullptr;
  if (!Device) {
    InstanceReporter->Report(
        ErrorDetail::CreateError(ErrorCode::INSTANCE_REQUEST_NO_DEVICE));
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
  float ViewPortHeight = TotalWindowWidth * RelativeVPDimensions[3];

  // the instance is numbered by the seat's player. for local play that is
  // also its slot plus one, which is what the overlay and config names built
  // from this number have always assumed
  const int PlayerId = NewSeat->PlayerId;
  InputTranslator* Translator = new InputTranslator(
      Device, ViewPortWidth, ViewPortHeight, PlayerId,
      RS.GetRenderWindowDimensions());
  Player* InstancePlayer = new Player(PlayerId);
  InteractionWheel* NewUIInteractionWheel =
      new InteractionWheel(Translator, PlayerId, Factory, InstancePlayer);
  PlayerUI* NewPlayerUI = new PlayerUI(InstancePlayer, PlayerId);
  GameInstance* NewInstance =
      new GameInstance(InstanceReporter, MainInbox, Device, Translator,
                       NewUIInteractionWheel, NewPlayerUI, InstancePlayer,
                       PlayerId);
  // the seat's input goes to the instance's one inbox, which hands it to the
  // translator on the instance's own thread
  NewSeat->Inbox = NewInstance->LocalQueue;

  GameInstances.push_back(NewInstance);
  InstanceViewports.emplace(NewInstance, VP);

  // the same number the translator, wheel and player were given above - the
  // viewport needs it too so per player screen space UI drawn over it can
  // name its overlay after the right player
  VP->RegisterControllingDevice(Device, PlayerId);

  // the render side sends the instance its camera each frame, and the
  // simulation its selection results and production, all on its one inbox
  VP->SendCameraTo(NewInstance->LocalQueue);
  Factory->LinkInbox->Enqueue(
      RegisterPlayerInboxEvent(PlayerId, NewInstance->LocalQueue));
}

const std::vector<GameInstance*>& InstanceOverseer::GetInstances() const {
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

  for (GameInstance* Instance : GameInstances) {
    Futures.push_back(InstanceThreadPool.submit_task(
        [Instance, DeltaTime]() { Instance->Run(DeltaTime); }));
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

void InstanceOverseer::MoveViewport2DOrbit(UpstreamOrbitViewport2DEvent Event) {
  RenderSystem& RS = RenderSystem::GetInstance();
  ViewPortController* ViewPortToMove = nullptr;
  try {
    ViewPortToMove = InstanceViewports.at(Event.InstanceRequesting);
  } catch (std::exception e) {
    InstanceReporter->Report(ErrorDetail::CreateError(
        ErrorCode::BAD_VIEWPORT_CONTROL_REQUEST,
        fmt::format("a game instance was not associated with any viewport to "
                    "be controlled")));
    return;
  }

  RS.RenderQueue->Enqueue(
      ChangeCameraOrbitAngleEvent(Event.RelativeMotion, ViewPortToMove));
}

void InstanceOverseer::ChangeOrbitDepth(ChangeOrbitDepthEvent Event) {
  RenderSystem& RS = RenderSystem::GetInstance();
  ViewPortController* ViewPortToMove = nullptr;
  try {
    ViewPortToMove = InstanceViewports.at(Event.InstanceRequesting);
  } catch (std::exception e) {
    InstanceReporter->Report(ErrorDetail::CreateError(
        ErrorCode::BAD_VIEWPORT_CONTROL_REQUEST,
        fmt::format("a game instance was not associated with any viewport to "
                    "be controlled")));
    return;
  }

  RS.RenderQueue->Enqueue(
      ChangeCameraOrbitDepthEvent(Event.WheelDelta, ViewPortToMove));
}
