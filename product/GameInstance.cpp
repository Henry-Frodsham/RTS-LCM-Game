// Copyright (c) 2025 Henry Frodsham
#include "GameInstance.h"

#include <type_traits>
#include <variant>

#include "InstanceEvent.h"
#include "InstanceInboxEvent.h"

// a game instance class, a self contained class responsible for coordinating
// and running an instance thread
GameInstance::GameInstance(ErrorReporter* ParentR, EventQueue* ParentQ,
                           InputDevice* Device,
                           InputTranslator* DeviceTranslator,
                           InteractionWheel* NewUIInteractionWheel,
                           PlayerUI* PlayerInterface, Player* InstancePlayer,
                           int ThreadNumber)
    : ParentReporter(ParentR),
      UpstreamQueue(ParentQ),
      InstanceDevice(Device),
      InstanceTranslator(DeviceTranslator),
      InstanceNumber(ThreadNumber),
      PlayerUIOverlay(PlayerInterface),
      InstanceUIWheel(NewUIInteractionWheel),
      GamePlayer(InstancePlayer) {
  LocalBus = new EventBus();
  LocalQueue = new EventQueue(LocalBus);

  // raw input, reconnect prompts, resizes and config reloads all land on the
  // translator, and the wheel's button presses on the wheel
  InstanceTranslator->Listen(*LocalBus);
  InstanceUIWheel->Listen(*LocalBus, LocalQueue);

  InstanceCursor = new Cursor(InstanceTranslator, InstanceNumber);

  PlayerControl = new PlayerGeneralControl(InstanceTranslator, UpstreamQueue,
                                           InstanceUIWheel);

  // what the render and world threads send about the game
  LocalBus->Subscribe<CameraFrameEvent>(
      [this](const CameraFrameEvent& Event) {
        PlayerControl->OnCameraFrame(Event);
      });
  LocalBus->Subscribe<SelectionResultEvent>(
      [this](const SelectionResultEvent& Event) {
        InstanceUIWheel->ApplySelectionResult(Event.Result);
      });
  LocalBus->Subscribe<UnitProgressEvent>(
      [this](const UnitProgressEvent& Event) {
        GamePlayer->AddUnitProgress(Event.Progress);
      });
}

void GameInstance::Run(float DT) {
  // this frame's input is built from what arrived since the last one
  InstanceTranslator->BeginFrame();
  LocalQueue->Dispatch();
  InstanceTranslator->Update(DT);
  for (const InstanceAction& Action : InstanceTranslator->TakeActions()) {
    HandleAction(Action);
  }

  PlayerUIOverlay->Update();
  ApplyControlFrame(PlayerControl->Update(DT));
}

void GameInstance::HandleAction(const InstanceAction& Action) {
  std::visit(
      [this](const auto& Cmd) {
        using Command = std::decay_t<decltype(Cmd)>;
        if constexpr (std::is_same_v<Command, ContextActionCommand>) {
          InstanceUIWheel->OnContextActionCommand(Cmd);
        } else if constexpr (std::is_same_v<Command, BackActionCommand>) {
          InstanceUIWheel->OnBackActionCommand(Cmd);
        } else if constexpr (std::is_same_v<Command, DragSelectCommand>) {
          PlayerControl->OnSelectDrag(Cmd);
        }
      },
      Action);
}

void GameInstance::ApplyControlFrame(const ControlFrame& Frame) {
  // the relative motion is read here rather than carried in the frame, so
  // the orbit uses the translator's value as it is now
  if (Frame.OrbitCamera) {
    UpstreamQueue->Enqueue(UpstreamOrbitViewport2DEvent(
        InstanceTranslator->GetRelativeMotion(), this));
  }
  if (Frame.CursorMoved) {
    InstanceCursor->Update();
  }
  if (Frame.Zoom) {
    UpstreamQueue->Enqueue(ChangeOrbitDepthEvent(
        InstanceTranslator->GetPreciseMouseWheelY(), this));
  }
}
