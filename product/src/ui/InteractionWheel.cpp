// Copyright (c) 2025 Henry Frodsham
#include "ui/InteractionWheel.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/GameErrorManifest.h"
#include "engine/core/ErrorReporter.h"
#include "engine/ui/OverlayName.h"
#include "engine/ui/UiStyle.h"
#include "sim/UnitRenderEvent.h"

InteractionWheel::InteractionWheel(InputTranslator* Device, int ThreadNum,
                                   ECSHelper* Interactor, Player* Play) {
  DeviceState = Device;
  ThreadID = ThreadNum;
  SimPlayerId = ThreadNum;
  Factory = Interactor;
  GamePlayer = Play;
  // the buttons go in the player's overlay, which is made here. the buttons
  // themselves are made when the wheel first needs them
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      CreateOverlayEvent(OverlayName(), DeviceState->ManagedDevice));
}

std::string InteractionWheel::OverlayName() const {
  return PlayerOverlayName(ThreadID);
}

std::string InteractionWheel::SlotName(int Slot) const {
  return "interaction_wheel_" + std::to_string(Slot) + "_" +
         std::to_string(ThreadID);
}

std::string InteractionWheel::SlotTextName(int Slot) const {
  return SlotName(Slot) + "_text";
}

void InteractionWheel::Listen(EventBus& InstanceBus, EventQueue* Inbox) {
  ButtonInbox = Inbox;
  InstanceBus.Subscribe<WheelSlotPressedCommand>(
      [this](const WheelSlotPressedCommand& Cmd) { OnSlotPressed(Cmd); });
  NamePrompt = std::make_unique<CityNamePrompt>(DeviceState, Inbox, ThreadID);
  InstanceBus.Subscribe<CityNameConfirmedCommand>(
      [this](const CityNameConfirmedCommand&) { OnCityNameConfirmed(); });
  InstanceBus.Subscribe<CityNameCancelledCommand>(
      [this](const CityNameCancelledCommand&) { OnCityNameCancelled(); });
  InstanceBus.Subscribe<VillageConfirmedCommand>(
      [this](const VillageConfirmedCommand&) { OnVillageConfirmed(); });
  InstanceBus.Subscribe<VillageCancelledCommand>(
      [this](const VillageCancelledCommand&) { OnVillageCancelled(); });
  SettlementPrompter =
      std::make_unique<SettlementPrompt>(DeviceState, Inbox, ThreadID);
  InstanceBus.Subscribe<SettlementConfirmedCommand>(
      [this](const SettlementConfirmedCommand&) { OnSettlementConfirmed(); });
  InstanceBus.Subscribe<SettlementCancelledCommand>(
      [this](const SettlementCancelledCommand&) { OnSettlementCancelled(); });
  RoadPrompter = std::make_unique<RoadPrompt>(DeviceState, Inbox, ThreadID);
  InstanceBus.Subscribe<RoadBuildConfirmedCommand>(
      [this](const RoadBuildConfirmedCommand&) { OnRoadBuildConfirmed(); });
  InstanceBus.Subscribe<RoadBuildCancelledCommand>(
      [this](const RoadBuildCancelledCommand&) { OnRoadBuildCancelled(); });
}

void InteractionWheel::OnCityNameConfirmed() {
  if (!NamePrompt) {
    return;
  }
  if (std::optional<SpawnBlueprintCommand> City = NamePrompt->Confirm()) {
    Factory->CommandQueue->Enqueue(std::move(*City));
    EndSettlement();
  }
}

void InteractionWheel::OnVillageConfirmed() {
  if (!Villager || !Villager->IsOpen()) return;
  if (std::optional<FoundVillageCommand> Village =
          Villager->Confirm(SimPlayerId)) {
    Factory->CommandQueue->Enqueue(std::move(*Village));
  }
  EndSettlement();
}

void InteractionWheel::OnVillageCancelled() {
  if (IsFoundingVillage()) EndSettlement();
}

void InteractionWheel::OnCityNameCancelled() {
  if (IsNamingCity()) EndSettlement();
}

// nothing is asked of the simulation until the cursor finds ground
void InteractionWheel::BeginSettlement(const WheelOption& Option) {
  if (!SettlementPrompter || !CanAfford(Option)) return;
  // the wheel makes way for the prompts
  Close();
  Placing = PlaceStep::PickSpot;
  PlacingOption = Option;
  PlaceSpot = GlobeRayHit();
  Survey.reset();
  SettlementPrompter->Open(
      Option.Kind == WheelActionKind::Village ? "village" : "city");
}

// once for each tile the cursor crosses. the hit is kept, so what is locked
// and placed is exactly what was drawn and surveyed
void InteractionWheel::PreviewSettlement(const GlobeRayHit& Hit) {
  if (Placing != PlaceStep::PickSpot || Hit.TileID == PlaceSpot.TileID) return;
  PlaceSpot = Hit;
  Survey.reset();
  Factory->LocalQueue->Enqueue(PreviewSettlementCommand(
      SimPlayerId, PlacingOption.Blueprint, Hit.HitPoint));
}

// a click can come before the simulation has answered for its tile. it is
// locked, and let go of again if the answer is that it won't do
void InteractionWheel::ConfirmSettlementSpot(const GlobeRayHit& Hit) {
  if (Placing != PlaceStep::PickSpot || !Hit.DidHit) return;
  PreviewSettlement(Hit);
  if (Survey && !Survey->Valid()) return;
  Placing = PlaceStep::Confirm;
  SettlementPrompter->Show(SettlementPrompt::Step::Confirm);
}

void InteractionWheel::ApplyPlacementSurvey(const PlacementSurveyEvent& Found) {
  const bool Waiting =
      Placing == PlaceStep::PickSpot || Placing == PlaceStep::Confirm;
  if (!Waiting || Found.Position != PlaceSpot.HitPoint) return;
  Survey = Found;
  SettlementPrompter->ShowSurvey(Found);
  if (Placing == PlaceStep::Confirm && !Found.Valid()) StepBackSettlement();
}

void InteractionWheel::OnSettlementConfirmed() {
  if (Placing != PlaceStep::Confirm || !Survey) return;
  Placing = PlaceStep::Details;
  SettlementPrompter->Show(SettlementPrompt::Step::Hidden);
  if (PlacingOption.Kind == WheelActionKind::Village) {
    AskSpecialisation();
  } else {
    AskCityName();
  }
}

void InteractionWheel::OnSettlementCancelled() {
  if (Placing == PlaceStep::Confirm) StepBackSettlement();
}

void InteractionWheel::AskCityName() {
  const CityConstructionInfo Info = GamePlayer->PreCityPlace();
  NamePrompt->Open(
      SpawnBlueprintCommand(PlacingOption.Blueprint, Info.NodeName,
                            Info.EntName, PlaceSpot.HitPoint,
                            PlaceSpot.SurfaceNormal, PlaceSpot.HitBiome,
                            SimPlayerId),
      "City " + std::to_string(GamePlayer->Cities));
}

void InteractionWheel::AskSpecialisation() {
  if (!Villager) {
    Villager = std::make_unique<VillagePrompt>(
        DeviceState, ButtonInbox, ThreadID, PlacingOption.Choices);
  }
  if (!Villager->Open(PlaceSpot.HitPoint, PlaceSpot.HitBiome)) {
    EndSettlement();
  }
}

bool InteractionWheel::StepBackSettlement() {
  if (Placing == PlaceStep::None) return false;
  if (Placing == PlaceStep::Confirm) {
    // the preview stays until the cursor finds another tile
    Placing = PlaceStep::PickSpot;
    SettlementPrompter->Show(SettlementPrompt::Step::PickSpot);
  } else {
    EndSettlement();
  }
  return true;
}

void InteractionWheel::EndSettlement() {
  ForgetSettlement();
  // hidden by the simulation too, once it has dealt with any preview still
  // queued
  Factory->LocalQueue->Enqueue(
      PreviewSettlementCommand(SimPlayerId, "", Vec3::Zero()));
}

void InteractionWheel::ForgetSettlement() {
  Placing = PlaceStep::None;
  Survey.reset();
  if (SettlementPrompter) {
    SettlementPrompter->Show(SettlementPrompt::Step::Hidden);
  }
  if (NamePrompt) NamePrompt->Cancel();
  if (Villager) Villager->Cancel();
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      UpdateSettlementPreviewEvent(SimPlayerId));
}

void InteractionWheel::PreviewSpot(const GlobeRayHit& Hit) {
  PreviewRoadEnd(Hit);
  PreviewSettlement(Hit);
}

void InteractionWheel::ConfirmSpot(const GlobeRayHit& Hit) {
  if (IsPickingRoadEnd()) {
    ConfirmRoadEnd(Hit);
  } else {
    ConfirmSettlementSpot(Hit);
  }
}

void InteractionWheel::ApplySelectionResult(SelectionResult Result) {
  Selection.ReplaceWith(std::move(Result.Selection));
  LatestOptions = std::move(Result.Options);

  // a click on open ground is also where the wheel puts a new unit
  if (Result.Ground.DidHit) {
    Position = Result.Ground.HitPoint;
    SurfaceNormal = Result.Ground.SurfaceNormal;
    SelectedBiome = Result.Ground.HitBiome;
    HasGround = true;
  }

  if (Visibility) {
    ShowOpenWheel();
  }
}

// BACK is the deliberate "I am done with these units" action, and the only
// thing that empties the selection
void InteractionWheel::OnBackActionCommand(BackActionCommand Cmd) {
  if (StepBackRoad() || StepBackSettlement()) {
    return;
  }
  Factory->LocalQueue->Enqueue(ClearSelectionCommand(SimPlayerId));
}

void InteractionWheel::PreviewGround(const GlobeRayHit& Hit) {
  Position = Hit.HitPoint;
  SurfaceNormal = Hit.SurfaceNormal;
  SelectedBiome = Hit.HitBiome;
  HasGround = true;

  // PlayerGeneralControl only finds ground while the gesture is held, and
  // tells the wheel the gesture started first, so this is a safeguard
  if (!PreviewActive) {
    return;
  }
  PreviewHasTarget = true;

  // one line is drawn for the group, from whichever unit leads it. every
  // selected unit is going to the same tile, and the render side has one
  // preview object per player (RenderSystem::PathPreviewLines), so drawing a
  // second would only overwrite the first
  const entt::entity PreviewFor = Selection.Lead();
  if (PreviewFor == entt::null) {
    return;
  }

  const uint32_t HoveredTile = Hit.TileID;
  if (HoveredTile == LastPreviewedTile) {
    return;
  }
  LastPreviewedTile = HoveredTile;

  Factory->LocalQueue->Enqueue(PreviewPathCommand(
      PreviewFor, Position, SelectedBiome, SimPlayerId));
}

void InteractionWheel::SetPreviewActive(bool Active) {
  if (PreviewActive == Active) {
    return;
  }
  PreviewActive = Active;
  if (Active) {
    // a new gesture has found nothing yet, whatever the last one did
    PreviewHasTarget = false;
  } else {
    LastPreviewedTile = InvalidTileID;
    // hidden straight away, then again by the simulation once it has
    // dropped any search still running, which would otherwise finish later
    // and put the line back
    RenderSystem::GetInstance().RenderQueue->Enqueue(
        UpdatePathPreviewEvent({}, false, SimPlayerId));
    Factory->LocalQueue->Enqueue(CancelPathPreviewCommand(SimPlayerId));
  }
}

// the preview only ever showed the lead unit's route, but the order was given
// to the whole group, so every selected unit is sent. each is validated and
// pathed on its own by ECSHelper::MoveUnit, so anything in the
// set that cant make the trip - a city, a land unit sent to sea - simply
// doesnt move rather than spoiling the order for the rest. so does a unit
// that died since the simulation last reported the selection
void InteractionWheel::CommitPathPreview() {
  // a gesture that never found ground has nowhere to send anybody
  if (!PreviewHasTarget) {
    return;
  }
  PreviewHasTarget = false;

  for (entt::entity Selected : Selection.Entities()) {
    Factory->CommandQueue->Enqueue(
        MoveUnitCommand(Selected, Position, SurfaceNormal,
                           SelectedBiome, SimPlayerId));
  }
}
void InteractionWheel::OnContextActionCommand(ContextActionCommand Cmd) {
  const ActionContext Context = Cmd.Context;
  if (StepBackRoad() || StepBackSettlement()) {
    return;
  }
  if (Visibility) {
    Close();
    return;
  }
  Visibility = true;

  OpenX = Context.MouseX;
  OpenY = Context.MouseY;
  ShowOpenWheel();
}

void InteractionWheel::Close() {
  Visibility = false;
  HideAllSlots();
  Shown.clear();
}

void InteractionWheel::Reset() {
  Close();
  ForgetSettlement();
  if (RoadPrompter) {
    RoadPrompter->Show(RoadPrompt::Step::Hidden);
  }
  Road = RoadStep::None;
  LastRoadTile = InvalidTileID;
  Selection.Reset();
  LatestOptions.clear();
  HasGround = false;
  PreviewHasTarget = false;
  PreviewActive = false;
  LastPreviewedTile = InvalidTileID;
  // the line a preview left on screen is the render side's to hide. nothing
  // is asked of the simulation, which has forgotten the game
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      UpdatePathPreviewEvent({}, false, SimPlayerId));
}

void InteractionWheel::EnsureSlots(int Count) {
  RenderSystem& RS = RenderSystem::GetInstance();
  for (; SlotsMade < Count; ++SlotsMade) {
    const int Slot = SlotsMade;
    // events processed in serial so chaining like this isnt careless
    // sized around its label when it is shown (ShowOpenWheel)
    RS.RenderQueue->Enqueue(OverlayAddBoxEvent({0.f, 0.f}, {0.f, 0.f},
                                               SlotName(Slot),
                                               UiStyle::Game().ButtonColour,
                                               OverlayName(), true));
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent{
        SlotName(Slot), SlotTextName(Slot), "", "WHITE", {0.f, 0.f},
        {1.f, 1.f}});
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName(), SlotName(Slot), false));
    RS.RenderQueue->Enqueue(ChangeOverlayVisibilityEvent(
        OverlayName(), SlotTextName(Slot), false));

    // the buttons are pressed on the main thread, so each press is sent
    // to the instance's inbox. without one (a wheel nobody called Listen
    // on) they have nowhere to go
    if (ButtonInbox) {
      RS.RenderQueue->Enqueue(RegisterOnPressCallBackEvent(
          OverlayName(), SlotName(Slot),
          [Slot](EventQueue& Queue, float, float) {
            Queue.Enqueue(WheelSlotPressedCommand(Slot));
          },
          ButtonInbox));
    }
  }
}

void InteractionWheel::ShowOpenWheel() {
  Shown.clear();
  for (const WheelOption& Option : LatestOptions) {
    if (CanAfford(Option)) {
      Shown.push_back(Option);
    }
  }

  const int Count = static_cast<int>(Shown.size());
  EnsureSlots(Count);
  RenderSystem& RS = RenderSystem::GetInstance();

  // one column, its first button's top left corner at the cursor and the
  // rest stacked above it. every button is the same height, so the stack can
  // be laid out here, but only the render side knows how wide each label is,
  // so each is fitted to its own
  const UiStyle& Style = UiStyle::Game();
  const float Height = Style.TextHeight + 2.f * Style.ButtonPaddingY;
  const float Pitch = Height + Style.ButtonPaddingY;
  for (int Slot = 0; Slot < SlotsMade; ++Slot) {
    const bool Visible = Slot < Count;
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName(), SlotName(Slot), Visible));
    RS.RenderQueue->Enqueue(ChangeOverlayVisibilityEvent(
        OverlayName(), SlotTextName(Slot), Visible));
    if (!Visible) {
      continue;
    }
    RS.RenderQueue->Enqueue(OverlayEditTextEvent(
        SlotTextName(Slot), OverlayName(), {-1.f, -1.f}, {-1.f, -1.f},
        "USE_OLD", Shown[Slot].Label));
    const float CentreY =
        OpenY + Height * 0.5f - Pitch * static_cast<float>(Slot);
    RS.RenderQueue->Enqueue(OverlayFitPanelToTextEvent(
        SlotName(Slot), SlotTextName(Slot), OverlayName(), {OpenX, CentreY},
        {Style.ButtonPaddingX, Style.ButtonPaddingY}, 0.f));
  }
}

void InteractionWheel::HideAllSlots() {
  RenderSystem& RS = RenderSystem::GetInstance();
  for (int Slot = 0; Slot < SlotsMade; ++Slot) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName(), SlotName(Slot), false));
    RS.RenderQueue->Enqueue(ChangeOverlayVisibilityEvent(
        OverlayName(), SlotTextName(Slot), false));
  }
}

bool InteractionWheel::CanAfford(const WheelOption& Option) const {
  if (Option.Kind != WheelActionKind::Spawn) {
    return true;
  }
  if (GamePlayer->Money < Option.Cost) {
    return false;
  }
  switch (Option.Archetype) {
    case EntityArchetype::City:
      return true;
    case EntityArchetype::Unit:
      return GamePlayer->AvailableUnits >= 1;
  }
  return false;
}

void InteractionWheel::OnSlotPressed(WheelSlotPressedCommand Cmd) {
  if (Cmd.Slot < 0 || Cmd.Slot >= static_cast<int>(Shown.size())) {
    return;
  }
  // copied: placing one can lay the wheel out again
  const WheelOption Option = Shown[Cmd.Slot];
  switch (Option.Kind) {
    case WheelActionKind::Spawn:
      if (Option.Archetype == EntityArchetype::City) {
        BeginSettlement(Option);
      } else {
        SpawnUnit(Option);
      }
      break;
    case WheelActionKind::Destroy:
      DestroySelection();
      break;
    case WheelActionKind::Road:
      BeginRoadPlacement();
      break;
    case WheelActionKind::Village:
      BeginSettlement(Option);
      break;
  }
}

// placed on the ground the player last clicked, if the blueprint may stand
// there and the player can still afford it. the simulation checks both again
// (ECSHelper::SpawnFromBlueprint)
void InteractionWheel::SpawnUnit(const WheelOption& Option) {
  if (!HasGround || !CanAfford(Option)) {
    return;
  }
  if (std::find(Option.Biomes.begin(), Option.Biomes.end(), SelectedBiome) ==
      Option.Biomes.end()) {
    return;
  }

  const UnitConstructionInfo Info = GamePlayer->PreUnitPlace();
  GamePlayer->AvailableUnits -= 1;
  Factory->CommandQueue->Enqueue(SpawnBlueprintCommand(
      Option.Blueprint, Info.NodeName, Info.EntName, Position, SurfaceNormal,
      SelectedBiome, SimPlayerId));

  // what is left may not be affordable any more
  if (Visibility) {
    ShowOpenWheel();
  }
}

// the selected city is to lay a road, to an end the player picks next. nothing
// is sent until they confirm it, and the simulation checks the rest then
// (ECSHelper::BuildRoad)
void InteractionWheel::BeginRoadPlacement() {
  if (!RoadPrompter) {
    return;
  }
  Close();
  Road = RoadStep::PickEnd;
  LastRoadTile = InvalidTileID;
  RoadPrompter->ShowQuote({});
  RoadPrompter->Show(RoadPrompt::Step::ConfirmEnd);
}

void InteractionWheel::SendRoadPreview(const GlobeRayHit& Hit) {
  if (Hit.TileID == LastRoadTile) {
    return;
  }
  LastRoadTile = Hit.TileID;
  RoadEnd = Hit.HitPoint;
  RoadQuote.reset();
  Factory->LocalQueue->Enqueue(PreviewRoadCommand(SimPlayerId, Hit.HitPoint));
}

void InteractionWheel::PreviewRoadEnd(const GlobeRayHit& Hit) {
  if (Road == RoadStep::PickEnd) {
    SendRoadPreview(Hit);
  }
}

// the path drawn is the one for the tile that was last previewed, so the one
// clicked is previewed first if the cursor has crossed into another since. the
// road goes to the point previewed, so what is laid is what was drawn
void InteractionWheel::ConfirmRoadEnd(const GlobeRayHit& Hit) {
  if (Road != RoadStep::PickEnd || !Hit.DidHit) {
    return;
  }
  SendRoadPreview(Hit);
  Road = RoadStep::Locking;
  SettleRoadEnd();
}

void InteractionWheel::SettleRoadEnd() {
  if (Road != RoadStep::Locking || !RoadQuote) return;
  if (!RoadQuote->Valid) {
    Road = RoadStep::PickEnd;
    return;
  }
  Road = RoadStep::Confirm;
  RoadPrompter->Show(RoadPrompt::Step::BuildRoad);
}

void InteractionWheel::ApplyRoadQuote(const RoadQuoteEvent& Quote) {
  // one that arrives after the road is dropped, or for a tile the cursor has
  // left, has nowhere to show
  if (!RoadPrompter || !IsPlacingRoad() || LastRoadTile == InvalidTileID ||
      Quote.Position != RoadEnd) {
    return;
  }
  RoadQuote = Quote;
  RoadPrompter->ShowQuote(Quote);
  SettleRoadEnd();
}

void InteractionWheel::OnRoadBuildConfirmed() {
  if (Road != RoadStep::Confirm) {
    ErrorReporter().Report(
        ErrorDetail::CreateError(GameErrorCode::ROAD_CONFIRM_NOT_PENDING));
    return;
  }
  RoadConfirmed = true;
  Factory->CommandQueue->Enqueue(BuildRoadCommand(SimPlayerId, RoadEnd));
  EndRoadPlacement();
}

void InteractionWheel::OnRoadBuildCancelled() {
  StepBackRoad();
}

bool InteractionWheel::TakeRoadConfirmed() {
  const bool Was = RoadConfirmed;
  RoadConfirmed = false;
  return Was;
}

bool InteractionWheel::StepBackRoad() {
  switch (Road) {
    case RoadStep::None:
      return false;
    case RoadStep::PickEnd:
    case RoadStep::Locking:
      EndRoadPlacement();
      return true;
    case RoadStep::Confirm:
      // the line stays until the cursor finds another tile
      Road = RoadStep::PickEnd;
      LastRoadTile = InvalidTileID;
      RoadPrompter->Show(RoadPrompt::Step::ConfirmEnd);
      return true;
  }
  return false;
}

void InteractionWheel::EndRoadPlacement() {
  Road = RoadStep::None;
  LastRoadTile = InvalidTileID;
  RoadPrompter->Show(RoadPrompt::Step::Hidden);
  // hidden now, and by the simulation once it has dealt with any preview
  // still queued
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      UpdatePathPreviewEvent({}, false, SimPlayerId));
  Factory->LocalQueue->Enqueue(CancelPathPreviewCommand(SimPlayerId));
}

// each selected entity the simulation will let its owner destroy goes. the
// selection is left as it is until the simulation reports it without them,
// since the wheel can't tell which of them were destroyable
void InteractionWheel::DestroySelection() {
  for (entt::entity Selected : Selection.Entities()) {
    Factory->CommandQueue->Enqueue(DestroyEntityCommand(Selected, SimPlayerId));
  }
}
