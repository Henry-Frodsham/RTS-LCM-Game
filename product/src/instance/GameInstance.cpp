// Copyright (c) 2025 Henry Frodsham
#include "instance/GameInstance.h"

#include <memory>
#include <type_traits>
#include <utility>
#include <variant>

#include "instance/InstanceEvent.h"
#include "sim/InstanceInboxEvent.h"

// a game instance class, a self contained class responsible for coordinating
// and running an instance thread
GameInstance::GameInstance(ErrorReporter* ParentR, EventQueue* ParentQ,
                           InputDevice* Device,
                           std::unique_ptr<Player> InstancePlayer,
                           std::unique_ptr<InputTranslator> DeviceTranslator,
                           std::unique_ptr<InteractionWheel> UIWheel,
                           std::unique_ptr<PlayerUI> PlayerInterface,
                           int ThreadNumber)
    : InstanceDevice(Device),
      InstanceNumber(ThreadNumber),
      ParentReporter(ParentR),
      UpstreamQueue(ParentQ),
      GamePlayer(std::move(InstancePlayer)),
      InstanceTranslator(std::move(DeviceTranslator)),
      LocalBus(std::make_unique<EventBus>()),
      LocalQueue(std::make_unique<EventQueue>(LocalBus.get())),
      InstanceUIWheel(std::move(UIWheel)),
      PlayerUIOverlay(std::move(PlayerInterface)) {
  // raw input, reconnect prompts, resizes and config reloads all land on the
  // translator, and the wheel's button presses on the wheel
  InstanceTranslator->Listen(*LocalBus);
  InstanceUIWheel->Listen(*LocalBus, LocalQueue.get());
  PlayerUIOverlay->Listen(*LocalBus, LocalQueue.get(),
                          InstanceTranslator->ManagedDevice);

  InstanceCursor =
      std::make_unique<Cursor>(InstanceTranslator.get(), InstanceNumber);

  PlayerControl = std::make_unique<PlayerGeneralControl>(
      InstanceTranslator.get(), UpstreamQueue, InstanceUIWheel.get());

  LocalBus->Subscribe<GameplayActiveEvent>(
      [this](const GameplayActiveEvent& Event) {
        SetGameplayActive(Event.Active);
      });
  LocalBus->Subscribe<AssignPlayerIdEvent>(
      [this](const AssignPlayerIdEvent& Event) {
        InstanceUIWheel->SetPlayerId(Event.PlayerId);
        PlayerUIOverlay->SetPlayerId(Event.PlayerId);
      });
  LocalBus->Subscribe<ClearPlayerEvent>([this](const ClearPlayerEvent&) {
    // nothing of the match is left in the instance. the player id was the
    // match's too: it is the instance number again until the next game
    // hands one out
    SetGameplayActive(false);
    GamePlayer->Reset();
    InstanceUIWheel->Reset();
    PlayerUIOverlay->Reset();
    InstanceUIWheel->SetPlayerId(InstanceNumber);
    PlayerUIOverlay->SetPlayerId(InstanceNumber);
  });

  // what the render and world threads send about the game
  LocalBus->Subscribe<CameraFrameEvent>(
      [this](const CameraFrameEvent& Event) {
        PlayerControl->OnCameraFrame(Event);
      });
  LocalBus->Subscribe<SelectionResultEvent>(
      [this](const SelectionResultEvent& Event) {
        InstanceUIWheel->ApplySelectionResult(Event.Result);
        PlayerUIOverlay->ApplySelectionResult(Event.Result);
      });
  LocalBus->Subscribe<CaravanEvent>([this](const CaravanEvent& Event) {
    PlayerUIOverlay->ApplyCaravan(Event.Caravan);
  });
  LocalBus->Subscribe<CityPopulationEvent>(
      [this](const CityPopulationEvent& Event) {
        PlayerUIOverlay->ApplyCityPopulation(Event.Heads, Event.Capacity);
        PlayerUIOverlay->ApplyCityClasses(Event);
      });
  LocalBus->Subscribe<CityProjectsEvent>(
      [this](const CityProjectsEvent& Event) {
        PlayerUIOverlay->ApplyCityProjects(Event);
      });
  LocalBus->Subscribe<CityBuildingsEvent>(
      [this](const CityBuildingsEvent& Event) {
        PlayerUIOverlay->ApplyCityBuildings(Event);
      });
  LocalBus->Subscribe<RoadQuoteEvent>([this](const RoadQuoteEvent& Event) {
    InstanceUIWheel->ApplyRoadQuote(Event);
  });
  LocalBus->Subscribe<PlacementSurveyEvent>(
      [this](const PlacementSurveyEvent& Event) {
        InstanceUIWheel->ApplyPlacementSurvey(Event);
      });
  LocalBus->Subscribe<MoneyEvent>([this](const MoneyEvent& Event) {
    GamePlayer->Money = Event.Money;
    PlayerUIOverlay->ShowMoney(Event.Money, Event.Trend);
    PlayerUIOverlay->ShowPool(Event.Pool);
  });
  LocalBus->Subscribe<CityResourcesEvent>(
      [this](const CityResourcesEvent& Event) {
        PlayerUIOverlay->ApplyCityResources(Event.Market);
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
  // W, A, S and D turn the globe only with nothing over it to be typed into
  // or clicked
  InstanceTranslator->SetKeyOrbitLocked(
      !GameplayActive || PlayerUIOverlay->HasPanelOpen() ||
      InstanceUIWheel->IsOpen() || InstanceUIWheel->IsNamingCity() ||
      InstanceUIWheel->IsFoundingVillage());
  InstanceTranslator->Update(DT);
  for (const InstanceAction& Action : InstanceTranslator->TakeActions()) {
    if (GameplayActive ||
        std::holds_alternative<PauseActionCommand>(Action)) {
      HandleAction(Action);
    }
  }

  PlayerUIOverlay->Update();
  if (GameplayActive) {
    PlayerUIOverlay->StandAside(InstanceUIWheel->IsPlacing());
    const ControlFrame Frame = PlayerControl->Update(DT);
    PlayerUIOverlay->ShowBiome(Frame.HoveredBiome);
    ApplyControlFrame(Frame);
  } else {
    ControlFrame CursorOnly;
    CursorOnly.CursorMoved = InstanceTranslator->HasRelativeMotion();
    ApplyControlFrame(CursorOnly);
  }
}

void GameInstance::SetGameplayActive(bool Active) {
  // being told the same thing twice changes nothing
  if (GameplayActive == Active) {
    return;
  }
  if (GameplayActive && !Active) {
    InstanceTranslator->CancelSelectDrag();
    PlayerControl->Interrupt();
    InstanceUIWheel->Close();
  }
  GameplayActive = Active;
  PlayerUIOverlay->ShowInGame(Active);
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
        } else if constexpr (std::is_same_v<Command, PauseActionCommand>) {
          // the application's state is the main thread's
          UpstreamQueue->Enqueue(Cmd);
        }
      },
      Action);
}

void GameInstance::ApplyControlFrame(const ControlFrame& Frame) {
  // the relative motion is read here rather than carried in the frame, so
  // the orbit uses the translator's value as it is now
  Vec2 Orbit = InstanceTranslator->GetKeyOrbit();
  if (Frame.OrbitCamera) {
    const Vec2 Dragged = InstanceTranslator->GetRelativeMotion();
    Orbit = Vec2(Orbit.x + Dragged.x, Orbit.y + Dragged.y);
  }
  if (Orbit != Vec2(0.f, 0.f)) {
    UpstreamQueue->Enqueue(UpstreamOrbitViewport2DEvent(Orbit, this));
  }
  if (Frame.CursorMoved) {
    InstanceCursor->Update();
  }
  // the wheel and LB/RB scroll an open window rather than zoom past it
  const float Wheel = InstanceTranslator->GetPreciseMouseWheelY();
  if (Frame.Zoom && !PlayerUIOverlay->Scroll(Wheel)) {
    UpstreamQueue->Enqueue(ChangeOrbitDepthEvent(Wheel, this));
  }
}
