// Copyright (c) 2025 Henry Frodsham
#include "GameInstance.h"

#include <type_traits>
#include <variant>

#include "InstanceEvent.h"

// a game instance class, a self contained class responsible for coordinating
// and running an instance thread
GameInstance::GameInstance(ErrorReporter* ParentR, EventQueue* ParentQ,
                           InputDevice* Device,
                           InputTranslator* DeviceTranslator,
                           InteractionWheel* NewUIInteractionWheel,
                           PlayerUI* PlayerInterface, Player* InstancePlayer,
                           ECSHelper* Simulation, int ThreadNumber)
    : ParentReporter(ParentR),
      UpstreamQueue(ParentQ),
      InstanceDevice(Device),
      InstanceTranslator(DeviceTranslator),
      InstanceNumber(ThreadNumber),
      SimulationResults(Simulation),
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
}

void GameInstance::Run(float DT) {
  // this frame's input is built from what arrived since the last one
  InstanceTranslator->BeginFrame();
  LocalQueue->Dispatch();
  InstanceTranslator->Update(DT);
  for (const InstanceAction& Action : InstanceTranslator->TakeActions()) {
    HandleAction(Action);
  }

  // what the simulation has for this player since the last frame
  InstanceUIWheel->TakeSelectionResults();
  GamePlayer->AddUnitProgress(SimulationResults->TakeUnitProgress(
      InstanceUIWheel->PlayerId()));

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
