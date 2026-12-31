// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "sim/ECSHelper.h"
#include "input/InputTranslator.h"
#include "instance/Player.h"
#include "ui/CityNamePrompt.h"
#include "ui/VillagePrompt.h"
#include "ui/InteractionWheelCallbackCommands.h"
#include "ui/RoadPrompt.h"
#include "ui/SettlementPrompt.h"
#include "engine/render/RenderSystem.h"
#include "sim/Tile.h"
#include "ui/UnitSelection.h"
#include "ui/UIEvent.h"
#include "sim/Biome.h"
#include "sim/Globe.h"
#include "sim/WheelOption.h"
#include "sim/WorldEvent.h"
#include <entt/entt.hpp>
#include <memory>  // NOLINT(build/include_order)
#include <optional>  // NOLINT(build/include_order)
#include <string>  // NOLINT(build/include_order)
#include <vector>  // NOLINT(build/include_order)

// the quick interaction wheel accessible through RT or right click.
//
// it has no buttons of its own. the simulation sends, with every selection
// result, the options the selection's components allow (WheelOption.h), and
// the wheel shows those it can afford when it is opened, one to a button:
// a city selected offers what it trains and to destroy it, a unit only to
// destroy it, and nothing selected the buildings a player may found. an
// option the selection can't use never appears. buttons are made the first
// time that many are needed and hidden when not, so how many there can be is
// up to the blueprints, not the wheel
class InteractionWheel {
 public:
  InteractionWheel(InputTranslator* Device, int ThreadNum,
                   ECSHelper* Interactor, Player* Play);

  // subscribes the wheel's button presses on the instance's bus, and keeps
  // the inbox they are sent to. the buttons are pressed on the main thread
  // (OverlayController), so a press reaches the wheel through the instance's
  // one inbox like anything else from another thread. until this is called
  // the wheel's buttons do nothing
  void Listen(EventBus& InstanceBus, EventQueue* Inbox);

  // what the simulation made of one of this player's select commands, from
  // a SelectionResultEvent on the instance's inbox: the selection to mirror,
  // the wheel options it allows, and for a click on open ground, where it
  // landed. an open wheel is laid out again with the new options
  void ApplySelectionResult(SelectionResult Result);

  // the options the simulation last sent, whether or not the wheel is open
  const std::vector<WheelOption>& Options() const { return LatestOptions; }

  // what the open wheel is showing, a button each, in order: the options the
  // player can afford when it was opened (CanAfford). empty while it is
  // closed
  const std::vector<WheelOption>& ShownOptions() const { return Shown; }

  bool IsOpen() const { return Visibility; }
  void Close();

  // the game is over: the wheel closes and forgets the match - the
  // selection, the options it was sent, the ground last clicked, a city
  // waiting for its name and the path preview - as when it was first made
  void Reset();

  // a press of the button in Slot, as the main thread sends it. a slot
  // the open wheel isn't showing does nothing
  void OnSlotPressed(WheelSlotPressedCommand Cmd);

  // placing a city or village starts with CITY or VILLAGE, and SettlementPrompt
  // sees it through. first the player picks the spot: a half transparent
  // preview of the settlement follows the cursor (PreviewSettlement), coloured
  // by whether it may stand there, until a click or trigger locks it
  // (ConfirmSettlementSpot). a spot the simulation says won't do can't be
  // locked. then they are asked to confirm it, and CANCEL goes back to picking.
  // last, the city is named or the village's specialisation chosen, below, and
  // it is sent. the wheel bind or BACK undoes a step, and the preview stays
  // until the settlement is sent or dropped. as with a road, the world is not
  // selectable meanwhile
  bool IsPlacingSettlement() const { return Placing != PlaceStep::None; }
  bool IsPickingSettlementSpot() const {
    return Placing == PlaceStep::PickSpot;
  }
  void PreviewSettlement(const GlobeRayHit& Hit);
  void ConfirmSettlementSpot(const GlobeRayHit& Hit);
  // what the simulation found at the spot previewed last
  void ApplyPlacementSurvey(const PlacementSurveyEvent& Found);
  void OnSettlementConfirmed();
  void OnSettlementCancelled();

  // a city waits for its name (CityNamePrompt) and is sent once it is
  // confirmed
  void OnCityNameConfirmed();
  void OnCityNameCancelled();
  bool IsNamingCity() const { return NamePrompt && NamePrompt->IsOpen(); }

  // a village waits for its specialisation
  // (VillagePrompt), and is sent once it is confirmed
  void OnVillageConfirmed();
  void OnVillageCancelled();
  bool IsFoundingVillage() const {
    return Villager && Villager->IsOpen();
  }

  // laying a road is two steps after BUILD ROAD is pressed, both shown by
  // RoadPrompt. first the player picks the road's end: the path it would take
  // follows the cursor (PreviewRoadEnd) until a click or trigger locks it
  // (ConfirmRoadEnd). once the simulation has found a path there, they are
  // asked "Build road?", and with none the end is let go of. CONFIRM orders it,
  // and CANCEL goes back to picking the end. cancelling while picking the end,
  // by the interaction wheel bind or BACK, drops the road. the world is not
  // selectable meanwhile (IsPlacingRoad), so another city can't be picked in
  // the middle of a road to it
  bool IsPlacingRoad() const { return Road != RoadStep::None; }
  bool IsPickingRoadEnd() const { return Road == RoadStep::PickEnd; }
  void PreviewRoadEnd(const GlobeRayHit& Hit);
  void ConfirmRoadEnd(const GlobeRayHit& Hit);
  // what the road previewed last would cost, from the simulation
  void ApplyRoadQuote(const RoadQuoteEvent& Quote);
  void OnRoadBuildConfirmed();
  void OnRoadBuildCancelled();

  // whether something is being placed on the ground, a road or a settlement,
  // and whether its spot is still being picked: then the ground under the
  // cursor goes to PreviewSpot, and a click's to ConfirmSpot
  bool IsPlacing() const { return IsPlacingRoad() || IsPlacingSettlement(); }
  bool IsPickingSpot() const {
    return IsPickingRoadEnd() || IsPickingSettlementSpot();
  }
  void PreviewSpot(const GlobeRayHit& Hit);
  void ConfirmSpot(const GlobeRayHit& Hit);
  // whether CONFIRM was pressed since this was last asked, and forgets it
  bool TakeRoadConfirmed();

  // the id this player's units and commands carry in the simulation. the
  // instance number until the game starts and ids are given out
  int PlayerId() const { return SimPlayerId; }
  void SetPlayerId(int Id) { SimPlayerId = Id; }

  void OnContextActionCommand(ContextActionCommand Cmd);

  // BACK (Q on a keyboard, B on a pad) is the only thing that empties the
  // selection now, unless a city is being named, when it cancels that.
  // clicking away from your units used to do it, which made
  // every misjudged click on the terrain throw the group away - and that
  // click is an order to face now, so it could not keep doing both
  void OnBackActionCommand(BackActionCommand Cmd);

  bool HasSelection() const { return !Selection.IsEmpty(); }

  // called every frame by PlayerGeneralControl - true while the hold-to-
  // preview gesture (right click / left trigger + a selected unit) is
  // active. going false hides the preview line and forgets the last
  // hovered tile, whether that's from a release or a deselection
  void SetPreviewActive(bool Active);

  // the ground under the cursor while hold-to-preview is held, found by
  // PlayerGeneralControl on this thread from its camera snapshot. a click or
  // a box drag doesn't come this way: each goes to the simulation as a
  // command (SelectAtCursorCommand, SelectInBoxCommand)
  void PreviewGround(const GlobeRayHit& Hit);

  // the hold-to-preview modifier was let go of: send the selection to the
  // ground the gesture last found, if it found any
  void CommitPathPreview();

  ECSHelper* Factory;

  Player* GamePlayer;

 private:
  InputTranslator* DeviceState;

  // the instance's inbox, where the wheel's buttons send their presses. null
  // until Listen
  EventQueue* ButtonInbox = nullptr;

  // made by Listen, as its buttons need the inbox
  std::unique_ptr<CityNamePrompt> NamePrompt;
  std::unique_ptr<RoadPrompt> RoadPrompter;
  std::unique_ptr<SettlementPrompt> SettlementPrompter;
  // made the first time VILLAGE is pressed, with that option's choices
  std::unique_ptr<VillagePrompt> Villager;

  // Locking is an end clicked that the simulation hasn't answered for yet
  enum class RoadStep { None, PickEnd, Locking, Confirm };
  RoadStep Road = RoadStep::None;
  // the end previewed last, and what the simulation found of a road to it,
  // once it has answered
  Vec3 RoadEnd = Vec3::Zero();
  std::optional<RoadQuoteEvent> RoadQuote;
  uint32_t LastRoadTile = InvalidTileID;
  bool RoadConfirmed = false;

  // Details is naming the city, or choosing the village's specialisation
  enum class PlaceStep { None, PickSpot, Confirm, Details };
  PlaceStep Placing = PlaceStep::None;
  WheelOption PlacingOption;
  // the ground previewed last, and what the simulation found there, once it
  // has answered
  GlobeRayHit PlaceSpot;
  std::optional<PlacementSurveyEvent> Survey;

  // every unit this player currently has selected, as the simulation last
  // reported it. a click picks one, a box drag picks as many as it encloses,
  // and holding the add-to-selection modifier makes either of those extend
  // the set rather than replace it
  UnitSelection Selection;

  // the ground last found under the cursor: by a click on open ground, or
  // by the hold-to-preview gesture. only meaningful once HasGround is set
  Vec3 Position = Vec3::Zero();
  Vec3 SurfaceNormal = Vec3::UnitY();
  BiomeType SelectedBiome = BiomeType::Ocean;
  bool HasGround = false;

  // whether the current preview gesture has found any ground. a release
  // only commits a move if it has: one held entirely over space would
  // otherwise send the selection to wherever the ground was last clicked
  bool PreviewHasTarget = false;

  bool PreviewActive = false;
  uint32_t LastPreviewedTile = InvalidTileID;

  // the options in the last selection result, and of those, the ones the
  // open wheel shows
  std::vector<WheelOption> LatestOptions;
  std::vector<WheelOption> Shown;

  // where the wheel was last opened, in the viewport's relative space. kept
  // so it can be laid out again when new options arrive while it is open
  float OpenX = 0.f;
  float OpenY = 0.f;

  // how many buttons have been made on the render side, each a panel with a
  // caption, all hidden until shown
  int SlotsMade = 0;
  void EnsureSlots(int Count);
  void ShowOpenWheel();
  void HideAllSlots();
  std::string OverlayName() const;
  std::string SlotName(int Slot) const;
  std::string SlotTextName(int Slot) const;

  // whether Player has what placing Option would spend. always so for a
  // village, whose placement prompt says when there isn't the money, rather
  // than VILLAGE vanishing while the city may still have more
  bool CanAfford(const WheelOption& Option) const;
  void SpawnUnit(const WheelOption& Option);
  void DestroySelection();
  void BeginRoadPlacement();
  void BeginSettlement(const WheelOption& Option);
  // asks for the name of the city, or the specialisation of the village, at
  // the spot confirmed
  void AskCityName();
  void AskSpecialisation();
  // undoes the latest settlement step. false if none was being placed
  bool StepBackSettlement();
  void EndSettlement();
  // closes the settlement's prompts and forgets it
  void ForgetSettlement();
  // undoes the latest road step: the locked end is let go of, or the road
  // dropped if it wasn't locked. false if no road was being placed
  bool StepBackRoad();
  void EndRoadPlacement();
  void SendRoadPreview(const GlobeRayHit& Hit);
  // asks "Build road?" of an end being locked, or lets go of it, once the
  // simulation has said whether there is a road to it
  void SettleRoadEnd();

  bool Visibility = false;

  // the instance's number, which its overlay and buttons are named by
  int ThreadID;
  int SimPlayerId;
};
