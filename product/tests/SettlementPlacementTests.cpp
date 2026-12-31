// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include <entt/entt.hpp>

#include "TestScene.h"
#include "DetachedRenderQueue.h"
#include "PlaceSettlement.h"
#include "TestGlobe.h"
#include "TestThreadIds.h"
#include "engine/core/ErrorReporter.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "input/InputTranslator.h"
#include "instance/Player.h"
#include "instance/PlayerGeneralControl.h"
#include "engine/render/RenderSystem.h"
#include "render/SceneColours.h"
#include "sim/CityBuildings.h"
#include "sim/CityComponents.h"
#include "sim/CityHousing.h"
#include "sim/ECSHelper.h"
#include "sim/Roads.h"
#include "sim/TransformComponent.h"
#include "sim/UnitRenderEvent.h"
#include "sim/Villages.h"
#include "ui/InteractionWheel.h"
#include "engine/ui/OverlayController.h"
#include "ui/PlayerUI.h"

// placing a city or village: a preview follows the cursor, coloured by
// whether it may stand there, with its biome on a banner over it and what the
// ground offers in a table at the side. a click
// locks it, a prompt confirms it, and what the preview allows is what the
// simulation places

namespace {
constexpr int kMe = 1;
const Vec3 kHere(1.f, 0.f, 0.f);
const Vec3 kThere(0.f, 1.f, 0.f);

OverlayController& Overlays() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  return *RS.GetOverlayController();
}

// a wheel wired as GameInstance wires it, offering CITY and VILLAGE
struct PlacingWorld {
  bool RenderReady = (RenderSystem::GetInstance().Init(), true);
  InputDevice Device{nullptr, InputDeviceType::KBM};
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  EventBus InstanceBus;
  EventQueue InstanceInbox{&InstanceBus};
  int Thread = NextTestThread();
  Player Owner{Thread};
  InputTranslator Translator{&Device, 800.f, 600.f, Thread, {800.f, 600.f}};
  InteractionWheel Wheel{&Translator, Thread, &Factory, &Owner};

  PlacingWorld() {
    Owner.Money = 500;
    Translator.Listen(InstanceBus);
    Wheel.Listen(InstanceBus, &InstanceInbox);
    WheelOption City;
    City.Kind = WheelActionKind::Spawn;
    City.Label = "CITY";
    City.Blueprint = "city";
    City.Archetype = EntityArchetype::City;
    WheelOption Village;
    Village.Kind = WheelActionKind::Village;
    Village.Label = "VILLAGE";
    Village.Blueprint = "village";
    Village.Choices = {{"farm", "Farm", {BiomeType::Plains}}};
    SelectionResult Selected;
    Selected.Options = {City, Village};
    Wheel.ApplySelectionResult(Selected);
  }
  // the prompt may have the keyboard, which outlives the test
  ~PlacingWorld() {
    Wheel.Reset();
    RenderSystem::GetInstance().RenderQueue->Dispatch();
  }

  void ContextAction() {
    Wheel.OnContextActionCommand(
        ContextActionCommand(ActionContext(0.5f, 0.5f, true, Thread, nullptr)));
  }
  void Begin(int Slot = 0) {
    ContextAction();
    InstanceInbox.Enqueue(WheelSlotPressedCommand(Slot));
    InstanceInbox.Dispatch();
  }
  template <typename Answer>
  void Press() {
    InstanceInbox.Enqueue(Answer{});
    InstanceInbox.Dispatch();
  }
  std::vector<PreviewSettlementCommand> Previews() {
    std::vector<PreviewSettlementCommand> Sent;
    for (QueuedCommand& Queued : Factory.LocalQueue->Take()) {
      if (auto* Each = std::get_if<PreviewSettlementCommand>(&Queued.Command)) {
        Sent.push_back(std::move(*Each));
      }
    }
    return Sent;
  }
  std::vector<SimCommand> Ordered() {
    std::vector<SimCommand> Sent;
    for (QueuedCommand& Queued : Factory.CommandQueue->Take()) {
      Sent.push_back(std::move(Queued.Command));
    }
    return Sent;
  }
  // the caption of a label that shows, or nothing for one that doesn't
  std::string Shown(const std::string& Name) const {
    const UiElement* Found = Overlays().GetModel().Find(
        Name + "_text_" + std::to_string(Thread));
    return Found != nullptr && Found->Visible ? Found->Caption : "";
  }
  // the caption of a cell of the player's Table'th resource table, "0_good",
  // or nothing for one that doesn't show
  std::string Cell(const std::string& Name, int Table = 0) const {
    const UiElement* Found = FindCell(Name, Table);
    return Found != nullptr && Found->Visible ? Found->Caption : "";
  }
  std::string CellColour(const std::string& Name) const {
    const UiElement* Found = FindCell(Name, 0);
    return Found != nullptr ? Found->TextColour : "missing";
  }
  const UiElement* FindCell(const std::string& Name, int Table) const {
    return Overlays().GetModel().Find(
        "settlement_resources_" + std::to_string(Table) + "_" + Name + "_" +
        std::to_string(Thread));
  }
};
}  // namespace

// ------------------------------------------------------------ the steps

TEST_CASE("Settlement placement - CITY asks for a spot and orders nothing") {
  PlacingWorld World;
  World.Begin();
  CHECK(World.Wheel.IsPickingSpot());
  CHECK_FALSE(World.Wheel.IsOpen());
  CHECK_FALSE(World.Wheel.IsNamingCity());
  CHECK_EQ(World.Shown("settlement_pick_title"),
           "Choose where to place the city");
  CHECK_EQ(World.Shown("settlement_good"), "");
  CHECK_EQ(World.Shown("settlement_bad"), "");
  CHECK(World.Previews().empty());
  CHECK(World.Ordered().empty());
}

TEST_CASE("Settlement placement - the spot is previewed once for each tile "
          "the cursor crosses, and only while it is being picked") {
  PlacingWorld World;
  World.Wheel.PreviewSpot(GroundHit(3, kHere));
  CHECK(World.Previews().empty());
  World.Begin();
  World.Wheel.PreviewSpot(GroundHit(3, kHere));
  World.Wheel.PreviewSpot(GroundHit(3, kHere + Vec3(0.01f, 0.f, 0.f)));
  World.Wheel.PreviewSpot(GroundHit(4, kThere));
  const std::vector<PreviewSettlementCommand> Sent = World.Previews();
  REQUIRE_EQ(Sent.size(), 2u);
  CHECK_EQ(Sent[0].Blueprint, "city");
  CHECK_EQ(Sent[0].Position, kHere);
  CHECK_EQ(Sent[0].PlayerId, World.Wheel.PlayerId());
  CHECK_EQ(Sent[1].Position, kThere);

  World.Wheel.ConfirmSpot(GroundHit(4, kThere));
  World.Wheel.PreviewSpot(GroundHit(5, kHere));
  CHECK(World.Previews().empty());
}

TEST_CASE("Settlement placement - a spot is locked, confirmed, named, and "
          "founded exactly where it was previewed") {
  PlacingWorld World;
  World.Begin();
  World.Wheel.PreviewSpot(GroundHit(3, kHere));
  World.Wheel.ApplyPlacementSurvey(SurveyOf(kHere));
  CHECK_EQ(World.Shown("settlement_good"), "Can be placed here");
  // elsewhere on the tile the preview stands on
  World.Wheel.ConfirmSpot(GroundHit(3, kHere + Vec3(0.01f, 0.f, 0.f)));
  CHECK_FALSE(World.Wheel.IsPickingSpot());
  CHECK_EQ(World.Shown("settlement_confirm_title"), "Place the city here?");
  CHECK_FALSE(World.Wheel.IsNamingCity());

  World.Press<SettlementConfirmedCommand>();
  CHECK(World.Wheel.IsNamingCity());
  CHECK(World.Wheel.IsPlacing());
  CHECK_EQ(World.Shown("settlement_confirm_title"), "");
  CHECK(World.Ordered().empty());
  World.Previews();

  World.Press<CityNameConfirmedCommand>();
  const std::vector<SimCommand> Sent = World.Ordered();
  REQUIRE_EQ(Sent.size(), 1u);
  const auto* City = std::get_if<SpawnBlueprintCommand>(&Sent[0]);
  REQUIRE(City != nullptr);
  CHECK_EQ(City->Position, kHere);
  CHECK_EQ(City->Name, "City 1");
  CHECK_FALSE(World.Wheel.IsPlacing());
  // the preview is taken away
  const std::vector<PreviewSettlementCommand> Hidden = World.Previews();
  REQUIRE_EQ(Hidden.size(), 1u);
  CHECK(Hidden[0].Blueprint.empty());
}

TEST_CASE("Settlement placement - a village's spot is confirmed, then its "
          "specialisation chosen") {
  PlacingWorld World;
  World.Begin(1);
  CHECK_EQ(World.Shown("settlement_pick_title"),
           "Choose where to place the village");
  LockSpot(&World.Wheel, kHere);
  CHECK(World.Wheel.IsFoundingVillage());
  CHECK_EQ(World.Previews()[0].Blueprint, "village");
  World.Press<VillageConfirmedCommand>();
  const std::vector<SimCommand> Sent = World.Ordered();
  REQUIRE_EQ(Sent.size(), 1u);
  const auto* Village = std::get_if<FoundVillageCommand>(&Sent[0]);
  REQUIRE(Village != nullptr);
  CHECK_EQ(Village->Position, kHere);
  CHECK_EQ(Village->Specialisation, "farm");
  CHECK_FALSE(World.Wheel.IsPlacing());
}

TEST_CASE("Settlement placement - a spot that won't do says why and can't be "
          "locked, or confirmed if it was clicked before the answer came") {
  PlacingWorld World;
  World.Begin();
  World.Wheel.PreviewSpot(GroundHit(3, kHere));
  World.Wheel.ApplyPlacementSurvey(
      SurveyOf(kHere, PlacementProblem::Crowded));
  CHECK_EQ(World.Shown("settlement_bad"), "Too close to another settlement");
  CHECK_EQ(World.Shown("settlement_good"), "");
  World.Wheel.ConfirmSpot(GroundHit(3, kHere));
  CHECK(World.Wheel.IsPickingSpot());
  World.Wheel.ApplyPlacementSurvey(
      SurveyOf(kHere, PlacementProblem::NearCity));
  CHECK_EQ(World.Shown("settlement_bad"), "Too close to another city");

  World.Wheel.ConfirmSpot(GroundHit(4, kThere));
  CHECK_FALSE(World.Wheel.IsPickingSpot());
  // no answer yet: there is nothing to confirm
  World.Press<SettlementConfirmedCommand>();
  CHECK_FALSE(World.Wheel.IsNamingCity());
  // an answer for where the cursor was before is ignored
  World.Wheel.ApplyPlacementSurvey(
      SurveyOf(kHere, PlacementProblem::Crowded));
  CHECK_FALSE(World.Wheel.IsPickingSpot());
  World.Wheel.ApplyPlacementSurvey(SurveyOf(kThere, PlacementProblem::TooFar));
  CHECK(World.Wheel.IsPickingSpot());
  CHECK_EQ(World.Shown("settlement_bad"), "Too far from the city");
  CHECK(World.Ordered().empty());
}

TEST_CASE("Settlement placement - a click that found no ground locks "
          "nothing") {
  PlacingWorld World;
  World.Begin();
  World.Wheel.ConfirmSpot(GlobeRayHit());
  CHECK(World.Wheel.IsPickingSpot());
  CHECK(World.Previews().empty());
}

TEST_CASE("Settlement placement - CANCEL, the wheel bind and BACK undo a "
          "step, and a reset all of them") {
  PlacingWorld World;
  const auto Back = [&World]() {
    World.Wheel.OnBackActionCommand(BackActionCommand(
        ActionContext(0.f, 0.f, true, World.Thread, nullptr)));
  };
  World.Begin();
  World.Wheel.ConfirmSpot(GroundHit(3, kHere));
  World.Press<SettlementCancelledCommand>();
  CHECK(World.Wheel.IsPickingSpot());
  World.Wheel.ConfirmSpot(GroundHit(3, kHere));
  Back();
  CHECK(World.Wheel.IsPickingSpot());
  World.ContextAction();
  CHECK_FALSE(World.Wheel.IsPlacing());
  CHECK_FALSE(World.Wheel.IsOpen());
  CHECK_EQ(World.Shown("settlement_pick_title"), "");
  // with nothing being placed, the bind opens the wheel again
  World.ContextAction();
  CHECK(World.Wheel.IsOpen());
  World.ContextAction();

  World.Begin();
  LockSpot(&World.Wheel, kHere);
  Back();
  CHECK_FALSE(World.Wheel.IsNamingCity());
  CHECK_FALSE(World.Wheel.IsPlacing());

  World.Begin();
  LockSpot(&World.Wheel, kHere);
  World.Wheel.Reset();
  CHECK_FALSE(World.Wheel.IsPlacing());
  CHECK_FALSE(World.Wheel.IsNamingCity());
  // presses with nothing waiting do nothing
  World.Press<SettlementConfirmedCommand>();
  World.Press<CityNameConfirmedCommand>();
  CHECK(World.Ordered().empty());
}

TEST_CASE("Settlement placement - the table keeps every resource on its line "
          "as the ground changes, greying out what isn't there") {
  PlacingWorld World;
  World.Begin();
  CHECK_EQ(World.Cell("0_good"), "");
  World.Wheel.PreviewSpot(GroundHit(3, kHere));
  PlacementSurveyEvent Found = SurveyOf(kHere);
  Found.Cost = 100;
  Found.Resources = {
      {"Grain", 12, 140}, {"Wood", 0, 100}, {"Stone", kNoLevelCap, 100}};
  World.Wheel.ApplyPlacementSurvey(Found);
  CHECK_EQ(World.Shown("settlement_good"), "Can be placed here for 100");
  CHECK_EQ(World.Cell("heading_good"), "Resource");
  CHECK_EQ(World.Cell("0_good"), "Grain");
  CHECK_EQ(World.Cell("0_levels"), "12");
  CHECK_EQ(World.Cell("0_richness"), "140%");
  CHECK_EQ(World.Cell("1_good"), "Wood");
  CHECK_EQ(World.Cell("1_levels"), "-");
  CHECK_EQ(World.Cell("1_richness"), "-");
  CHECK_EQ(World.CellColour("1_good"), "#606060");
  CHECK_EQ(World.Cell("2_levels"), "No limit");
  CHECK_EQ(World.Cell("3_good"), "");

  World.Wheel.PreviewSpot(GroundHit(4, kThere));
  Found = SurveyOf(kThere);
  Found.Resources = {{"Grain", 0, 100}, {"Wood", 3, 180}, {"Stone", 0, 100}};
  World.Wheel.ApplyPlacementSurvey(Found);
  CHECK_EQ(World.Cell("0_good"), "Grain");
  CHECK_EQ(World.Cell("0_levels"), "-");
  CHECK_EQ(World.CellColour("0_good"), "#606060");
  CHECK_EQ(World.Cell("1_good"), "Wood");
  CHECK_EQ(World.Cell("1_levels"), "3");
  CHECK_EQ(World.CellColour("1_good"), "#40FF40");

  // a settlement of other goods has a table of its own, and one of none none
  World.Wheel.PreviewSpot(GroundHit(5, kHere));
  Found = SurveyOf(kHere, PlacementProblem::BadGround);
  Found.Biome = BiomeType::Ocean;
  Found.Resources = {{"Fish", 2, 100}};
  World.Wheel.ApplyPlacementSurvey(Found);
  CHECK_EQ(World.Shown("settlement_bad"), "Can't stand on Ocean");
  CHECK_EQ(World.Cell("0_good"), "");
  CHECK_EQ(World.Cell("0_good", 1), "Fish");
  Found.Resources.clear();
  World.Wheel.ApplyPlacementSurvey(Found);
  CHECK_EQ(World.Cell("0_good", 1), "");
  CHECK_EQ(World.Cell("heading_good", 1), "");

  // put away with the prompts
  Found.Resources = {{"Fish", 2, 100}};
  World.Wheel.ApplyPlacementSurvey(Found);
  CHECK_EQ(World.Cell("0_good", 1), "Fish");
  World.ContextAction();
  CHECK_EQ(World.Cell("0_good", 1), "");
}

TEST_CASE("Settlement placement - however many resources there are, the "
          "table stays on the screen") {
  PlacingWorld World;
  World.Begin();
  World.Wheel.PreviewSpot(GroundHit(3, kHere));
  PlacementSurveyEvent Found = SurveyOf(kHere);
  for (int i = 0; i < 60; ++i) {
    Found.Resources.push_back({"Good " + std::to_string(i), 1, 100});
  }
  World.Wheel.ApplyPlacementSurvey(Found);
  const UiElement* Box = Overlays().GetModel().Find(
      "settlement_resources_0_" + std::to_string(World.Thread));
  REQUIRE(Box != nullptr);
  CHECK(Box->Visible);
  CHECK_LE(Box->Top + Box->Height, 0.95f);
  CHECK_EQ(World.Cell("59_good"), "Good 59");
}

TEST_CASE("Settlement placement - each resource is coloured by how rich the "
          "ground is, red to yellow to green") {
  PlacingWorld World;
  World.Begin();
  World.Wheel.PreviewSpot(GroundHit(3, kHere));
  PlacementSurveyEvent Found = SurveyOf(kHere);
  Found.Resources = {{"A", 1, 20},  {"B", 1, 50},  {"C", 1, 75},
                     {"D", 1, 100}, {"E", 1, 140}, {"F", 1, 180},
                     {"G", 1, 250}, {"H", 0, 20}};
  World.Wheel.ApplyPlacementSurvey(Found);
  const std::vector<std::string> Colours = {
      "#FF4040", "#FF4040", "#FF9F40", "#FFFF40",
      "#A0FF40", "#40FF40", "#40FF40", "#606060"};
  for (std::size_t i = 0; i < Colours.size(); ++i) {
    CAPTURE(i);
    for (const std::string Column : {"_good", "_levels", "_richness"}) {
      CHECK_EQ(World.CellColour(std::to_string(i) + Column), Colours[i]);
    }
  }
}

TEST_CASE("Settlement placement - while one is placed, a click on the world "
          "selects nothing and a drag no box") {
  PlacingWorld World;
  EventQueue Upstream;
  PlayerGeneralControl Control(&World.Translator, &Upstream, &World.Wheel);
  Control.OnCameraFrame(CameraFrameEvent(CameraSnapshot{}, nullptr));
  World.Begin();
  const auto Gesture = [&](bool Box) {
    const ActionContext At(0.5f, 0.5f, true, World.Thread, nullptr);
    Control.OnSelectDrag(DragSelectCommand(At, 0.1f, 0.1f, DragPhase::Begin,
                                           false, false));
    Control.OnSelectDrag(DragSelectCommand(At, 0.1f, 0.1f, DragPhase::End,
                                           false, Box));
  };
  Gesture(false);
  Gesture(true);
  CHECK(World.Factory.LocalQueue->Empty());
  // and does once it isn't
  World.Wheel.Reset();
  Gesture(false);
  CHECK_FALSE(World.Factory.LocalQueue->Empty());
}

TEST_CASE("Settlement placement - the ground under the cursor is previewed "
          "each frame, but not behind the UI, where a click can't lock it") {
  PlacingWorld World;
  EventQueue Upstream;
  PlayerGeneralControl Control(&World.Translator, &Upstream, &World.Wheel);
  // a flat view of the middle of the globe, down the z axis
  CameraSnapshot Camera;
  Camera.InverseViewProjection[0][0] = 0.5f;
  Camera.InverseViewProjection[1][1] = 0.5f;
  Camera.InverseViewProjection[2][2] = -5.f;
  Camera.InverseViewProjection[3][3] = 1.f;
  Camera.Position = Vec3(0.f, 0.f, 5.f);
  World.Begin();
  Control.OnCameraFrame(CameraFrameEvent(Camera, &TestGlobe(),
                                         {ScreenRect{0.f, 0.f, 1.f, 1.f}}));
  Control.Update(0.f);
  CHECK(World.Previews().empty());
  Control.OnCameraFrame(CameraFrameEvent(Camera, &TestGlobe()));
  Control.Update(0.f);
  Control.Update(0.f);
  CHECK_EQ(World.Previews().size(), 1u);
}

TEST_CASE("Settlement placement - the city tab, which would cover the ground "
          "beside its city, stands aside meanwhile") {
  const int Thread = NextTestThread();
  Player Owner(Thread);
  PlayerUI UI(&Owner, Thread);
  UI.ShowInGame(true);
  SelectionResult Result;
  Result.City = "Sargot";
  UI.ApplySelectionResult(Result);
  CHECK(UI.HasPanelOpen());
  UI.StandAside(true);
  CHECK_FALSE(UI.HasPanelOpen());
  // the selection sent again meanwhile doesn't bring it back
  UI.ApplySelectionResult(Result);
  CHECK_FALSE(UI.HasPanelOpen());
  UI.StandAside(false);
  CHECK(UI.HasPanelOpen());

  // nor does it come back for a city no longer selected, or in a menu
  UI.StandAside(true);
  UI.ApplySelectionResult(SelectionResult());
  UI.StandAside(false);
  CHECK_FALSE(UI.HasPanelOpen());
  UI.ApplySelectionResult(Result);
  UI.StandAside(true);
  UI.ShowInGame(false);
  UI.StandAside(false);
  CHECK_FALSE(UI.HasPanelOpen());
}

// -------------------------------------------------------- the simulation

namespace {
// a globe of the size of the game's tiles (GlobeSettings.json: 100
// subdivisions at a radius of 0.5), with fewer of them so it builds quickly.
// TestGlobe's tiles are each wider than a city
const Globe& GameScaleGlobe() {
  static const Globe* Built = [] {
    constexpr float kGameSpacing = 0.006f;
    Globe* G = new Globe();
    std::string Why;
    G->Generate(75, 5555, {}, *LoadDeposits(DefaultDepositsPath(), &Why));
    G->SetTransform(Vec3::Zero(), 1.f);
    G->SetTransform(Vec3::Zero(), kGameSpacing / G->GetTileSpacing());
    return G;
  }();
  return *Built;
}

// the game's own blueprints on that globe, with a city of mine, selected
struct GameWorld {
  const Globe& G = GameScaleGlobe();
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue Render;
  ECSHelper Factory{&Registry, &Reporter, {&Render.Queue, &G}};
  EventBus PlayerBus;
  EventQueue PlayerInbox{&PlayerBus};
  std::vector<PlacementSurveyEvent> Surveys;
  std::vector<UpdateSettlementPreviewEvent> Ghosts;
  entt::entity City = entt::null;
  uint32_t Home = InvalidTileID;

  GameWorld() {
    std::string Why;
    Factory.SetCatalogue(
        *EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why));
    PlayerBus.Subscribe<PlacementSurveyEvent>(
        [this](const PlacementSurveyEvent& E) { Surveys.push_back(E); });
    Render.Bus.Subscribe<UpdateSettlementPreviewEvent>(
        [this](const UpdateSettlementPreviewEvent& E) { Ghosts.push_back(E); });
    Factory.LinkInbox->Enqueue(RegisterPlayerInboxEvent(kMe, &PlayerInbox));
    Factory.ApplyQueuedCommands();
    SetStartingMoney(&Registry, 1000);
  }

  PlacementSurveyEvent Ask(const std::string& Blueprint, uint32_t Tile) {
    Surveys.clear();
    Ghosts.clear();
    Factory.Apply(PreviewSettlementCommand(kMe, Blueprint,
                                           G.GetTileSurfacePosition(Tile)));
    PlayerInbox.Dispatch();
    Render.Queue.Dispatch();
    REQUIRE_EQ(Surveys.size(), 1u);
    REQUIRE_EQ(Ghosts.size(), 1u);
    CHECK_EQ(Ghosts[0].Valid, Surveys[0].Valid());
    CHECK_EQ(Ghosts[0].OwnerID, kMe);
    return Surveys[0];
  }

  // a city well inland, so there is land all round it
  void FoundCity() {
    for (uint32_t Tile = 0; Tile < G.GetTileCount(); Tile += 11) {
      if (!G.GetTile(Tile).IsLand()) continue;
      const std::vector<uint32_t> Near = TilesAround(G, Tile, 13);
      if (std::all_of(Near.begin(), Near.end(), [this](uint32_t Each) {
            const BiomeType Biome = G.GetTile(Each).GetBiome();
            return Biome != BiomeType::Ocean && Biome != BiomeType::Ice &&
                   Biome != BiomeType::Mountain;
          })) {
        Home = Tile;
        break;
      }
    }
    REQUIRE_NE(Home, InvalidTileID);
    City = Factory.SpawnFromBlueprint(SpawnBlueprintCommand(
        "city", "n", "e", G.GetTileSurfacePosition(Home),
        G.GetTileSurfaceNormal(Home), G.GetTile(Home).GetBiome(), kMe));
    REQUIRE(Registry.valid(City));
    Registry.emplace<SelectedComponent>(City, kMe);
  }
};
}  // namespace

TEST_CASE("Globe - the spacing given is about that between neighbours") {
  const Globe& G = GameScaleGlobe();
  CHECK_EQ(Globe().GetTileSpacing(), 0.f);
  double Total = 0.0;
  int Count = 0;
  for (uint32_t Tile = 0; Tile < G.GetTileCount(); ++Tile) {
    const class Tile& Here = G.GetTile(Tile);
    for (uint8_t i = 0; i < Here.GetNeighborCount(); ++i) {
      Total += (Here.GetCenter() - G.GetTile(Here.GetNeighbor(i)).GetCenter())
                   .Length() *
               G.GetRadius();
      ++Count;
    }
  }
  CHECK(G.GetTileSpacing() == doctest::Approx(Total / Count).epsilon(0.05));
}

TEST_CASE("Settlement preview - round a city of the game's, on tiles the "
          "game's size, there is ground for a village: a band clear of the "
          "city and no further than its reach") {
  GameWorld World;
  World.FoundCity();
  int Fits = 0;
  int Crowded = 0;
  int TooFar = 0;
  uint32_t Site = InvalidTileID;
  for (const uint32_t Tile : TilesAround(World.G, World.Home, 20)) {
    const PlacementSurveyEvent Found = World.Ask("village", Tile);
    if (Found.Valid()) {
      ++Fits;
      // the first found is the nearest, or about
      if (Site == InvalidTileID) Site = Tile;
    }
    Crowded += Found.Problem == PlacementProblem::Crowded;
    TooFar += Found.Problem == PlacementProblem::TooFar;
  }
  CHECK_GT(Fits, 20);
  CHECK_GT(Crowded, 20);
  CHECK_GT(TooFar, 20);

  // a city that has grown has its band further out, not none at all
  REQUIRE_NE(Site, InvalidTileID);
  auto& Zone = World.Registry.get<CityZoneComponent>(World.City);
  Zone.Radius *= 1.6f;
  CHECK_EQ(World.Ask("village", Site).Problem, PlacementProblem::Crowded);
  Fits = 0;
  for (const uint32_t Tile : TilesAround(World.G, World.Home, 20)) {
    Fits += World.Ask("village", Tile).Valid();
  }
  CHECK_GT(Fits, 20);
}

TEST_CASE("Settlement preview - what it allows is what is founded, and what "
          "it refuses is not") {
  GameWorld World;
  World.FoundCity();
  const EntityBlueprint* Blueprint =
      World.Factory.GetCatalogue().Find("village");
  REQUIRE(Blueprint != nullptr);
  const std::vector<uint32_t> Near = TilesAround(World.G, World.Home, 20);
  bool Refused = false;
  bool Founded = false;
  for (std::size_t i = 0; i < Near.size() && !Founded; ++i) {
    const PlacementSurveyEvent Found = World.Ask("village", Near[i]);
    if (!Found.Valid() && Refused) continue;
    // a specialisation the ground allows
    std::string Choice;
    for (const BuildingSpec& Each : Blueprint->Buildings.Buildings) {
      if (std::find(Each.Biomes.begin(), Each.Biomes.end(), Found.Biome) !=
          Each.Biomes.end()) {
        Choice = Each.Name;
      }
    }
    World.Factory.Apply(FoundVillageCommand(kMe, Found.Position, Choice));
    const std::size_t Has = VillagesOf(World.Registry, World.City).size();
    CHECK_EQ(Has, Found.Valid() ? 1u : 0u);
    Refused = Refused || !Found.Valid();
    Founded = Has > 0;
  }
  CHECK(Refused);
  CHECK(Founded);
}

TEST_CASE("Settlement preview - a city's says what its land offers, as the "
          "city founded there has it, and why it can't stand") {
  GameWorld World;
  bool Sea = false;
  bool Coast = false;
  bool Inland = false;
  for (uint32_t Tile = 0; Tile < World.G.GetTileCount(); Tile += 7) {
    const BiomeType Biome = World.G.GetTile(Tile).GetBiome();
    if (Biome == BiomeType::Ocean && !Sea) {
      Sea = true;
      CHECK_EQ(World.Ask("city", Tile).Problem, PlacementProblem::BadGround);
      // drawn where the cursor is, not pushed ashore
      const Vec3 At = World.G.GetTileSurfacePosition(Tile);
      CHECK_LT((World.Ghosts[0].Rings[0][0].Position - At).Length(), 0.003f);
      CHECK_EQ(World.Ghosts[0].Caption, "Ocean");
    }
    if (Biome != BiomeType::Plains || (Coast && Inland)) continue;
    const PlacementSurveyEvent Found = World.Ask("city", Tile);
    CHECK(Found.Valid());
    CHECK_EQ(Found.Biome, Biome);
    if (Found.Coast ? Coast : Inland) continue;
    (Found.Coast ? Coast : Inland) = true;
    CHECK(std::any_of(
        Found.Resources.begin(), Found.Resources.end(),
        [](const PlacementResource& Each) { return Each.Levels > 0; }));
    const UpdateSettlementPreviewEvent Ghost = World.Ghosts[0];
    CHECK_EQ(Ghost.Caption, Found.Coast ? "Plains, coastal" : "Plains, inland");
    CHECK_FALSE(Ghost.Rings.empty());
    CHECK_FALSE(Ghost.Houses.empty());

    // its zone is the one drawn, and it is on the coast if it said so
    World.Registry.clear();
    const entt::entity City =
        World.Factory.SpawnFromBlueprint(SpawnBlueprintCommand(
            "city", "n", "e", Found.Position,
            World.G.GetTileSurfaceNormal(Tile), Biome, kMe));
    REQUIRE(World.Registry.valid(City));
    const auto& Zone = World.Registry.get<CityZoneComponent>(City);
    const CityLayout Stands = LayOutCity(
        Zone.Middle, World.G.GetTileSurfaceNormal(Tile), Zone.Radius,
        static_cast<int32_t>(Ghost.Houses.size()), &World.G);
    CHECK(Ghost.Rings.back() == Stands.Outline);
    CHECK(Ghost.Houses == Stands.Houses);
    World.Registry.clear();
  }
  CHECK(Sea);
  CHECK(Coast);
  CHECK(Inland);
}

TEST_CASE("Settlement preview - a city keeps its blueprint's tiles from any "
          "other city, whoever owns it and however it has grown, and what "
          "is refused isn't founded") {
  GameWorld World;
  World.FoundCity();
  const EntityBlueprint* Blueprint = World.Factory.GetCatalogue().Find("city");
  REQUIRE(Blueprint != nullptr);
  CHECK_EQ(Blueprint->CitySpacing, 40);
  World.Registry.get<OwnershipComponent>(World.City).PlayerID = kMe + 1;
  World.Registry.remove<SelectedComponent>(World.City);
  auto& Zone = World.Registry.get<CityZoneComponent>(World.City);
  const Vec3 Middle = Zone.Middle;
  const float Spacing = 40.f * World.G.GetTileSpacing();
  const auto Away = [&World, &Middle](uint32_t Tile) {
    return (World.G.GetTileSurfacePosition(Tile) - Middle).Length();
  };
  const auto Found = [&World](uint32_t Tile) {
    return World.Registry.valid(
        World.Factory.SpawnFromBlueprint(SpawnBlueprintCommand(
            "city", "n", "e", World.G.GetTileSurfacePosition(Tile),
            World.G.GetTileSurfaceNormal(Tile),
            World.G.GetTile(Tile).GetBiome(), kMe)));
  };

  // the nearest that will do, and the furthest that is too near: a zone moved
  // back from the sea is measured from where it stands, so not on the coast
  uint32_t Nearest = InvalidTileID;
  uint32_t Furthest = InvalidTileID;
  for (uint32_t Tile = 0; Tile < World.G.GetTileCount(); Tile += 3) {
    if (!Blueprint->AllowsBiome(World.G.GetTile(Tile).GetBiome())) continue;
    const PlacementSurveyEvent Asked = World.Ask("city", Tile);
    if (Asked.Coast) continue;
    CHECK_EQ(Asked.Problem, Away(Tile) < Spacing ? PlacementProblem::NearCity
                                                 : PlacementProblem::None);
    if (Asked.Valid()) {
      if (Nearest == InvalidTileID || Away(Tile) < Away(Nearest)) {
        Nearest = Tile;
      }
    } else if (Furthest == InvalidTileID || Away(Tile) > Away(Furthest)) {
      Furthest = Tile;
    }
  }
  REQUIRE_NE(Nearest, InvalidTileID);
  REQUIRE_NE(Furthest, InvalidTileID);
  Zone.Radius *= 2.f;
  CHECK(World.Ask("city", Nearest).Valid());
  CHECK_FALSE(Found(Furthest));
  CHECK(Found(Nearest));
  // the new one keeps others away in turn
  CHECK_EQ(World.Ask("city", Nearest).Problem, PlacementProblem::NearCity);
}

TEST_CASE("Settlement preview - a city may stand near a village, but not on "
          "it") {
  GameWorld World;
  World.FoundCity();
  // the settlement there is now a village
  World.Registry.emplace<VillageComponent>(World.City);
  World.Registry.remove<SelectedComponent>(World.City);
  CHECK_EQ(World.Ask("city", World.Home).Problem, PlacementProblem::Crowded);
  CHECK_FALSE(World.Registry.valid(
      World.Factory.SpawnFromBlueprint(SpawnBlueprintCommand(
          "city", "n", "e", World.G.GetTileSurfacePosition(World.Home),
          World.G.GetTileSurfaceNormal(World.Home),
          World.G.GetTile(World.Home).GetBiome(), kMe))));
  int Fits = 0;
  for (const uint32_t Tile : TilesAround(World.G, World.Home, 13)) {
    Fits += World.Ask("city", Tile).Valid();
  }
  CHECK_GT(Fits, 20);
}

TEST_CASE("Settlement preview - the game's villages reach 9 tiles from their "
          "city, with a house from their first people") {
  GameWorld World;
  World.FoundCity();
  const EntityBlueprint* Blueprint =
      World.Factory.GetCatalogue().Find("village");
  REQUIRE(Blueprint != nullptr);
  CHECK_EQ(Blueprint->Village->Radius, 9);
  CHECK_EQ(Blueprint->Zone.PeoplePerHouse, 15);
  for (const uint32_t Tile : TilesAround(World.G, World.Home, 20)) {
    if (!World.Ask("village", Tile).Valid()) continue;
    CHECK_EQ(World.Ghosts[0].Houses.size(), 1u);
    return;
  }
  FAIL("no ground for a village");
}

TEST_CASE("Settlement preview - with no city, no money or no people to "
          "spare, a village says so, and no blueprint takes it away") {
  GameWorld World;
  CHECK_EQ(World.Ask("village", 0).Problem, PlacementProblem::NoCity);
  CHECK(World.Ghosts[0].Rings.empty());

  World.FoundCity();
  uint32_t Site = InvalidTileID;
  for (const uint32_t Tile : TilesAround(World.G, World.Home, 20)) {
    if (World.Ask("village", Tile).Valid()) Site = Tile;
  }
  REQUIRE_NE(Site, InvalidTileID);
  SetStartingMoney(&World.Registry, 0);
  CHECK_EQ(World.Ask("village", Site).Problem, PlacementProblem::Unaffordable);
  SetStartingMoney(&World.Registry, 1000);
  auto& People = World.Registry.get<CityPopulationComponent>(World.City);
  People.Heads = {};
  CHECK_EQ(World.Ask("village", Site).Problem, PlacementProblem::NoSettlers);

  for (const std::string Name : {"", "dragon", "unit"}) {
    World.Surveys.clear();
    World.Ghosts.clear();
    World.Factory.Apply(PreviewSettlementCommand(kMe, Name, Vec3::Zero()));
    World.PlayerInbox.Dispatch();
    World.Render.Queue.Dispatch();
    CHECK(World.Surveys.empty());
    REQUIRE_EQ(World.Ghosts.size(), 1u);
    CHECK(World.Ghosts[0].Rings.empty());
  }
}

TEST_CASE("Settlement preview - every good is listed once, in the same order "
          "whatever the ground, with levels only where it can be made") {
  GameWorld World;
  World.FoundCity();
  for (const std::string Blueprint : {"city", "village"}) {
    CAPTURE(Blueprint);
    std::vector<std::string> Order;
    std::vector<bool> Had;
    std::vector<bool> Lacked;
    for (uint32_t Tile = 0; Tile < World.G.GetTileCount(); Tile += 97) {
      const PlacementSurveyEvent Found = World.Ask(Blueprint, Tile);
      std::vector<std::string> Goods;
      for (const PlacementResource& Each : Found.Resources) {
        Goods.push_back(Each.Good);
      }
      if (Order.empty()) {
        Order = Goods;
        Had.resize(Order.size());
        Lacked.resize(Order.size());
      }
      REQUIRE(Goods == Order);
      for (std::size_t i = 0; i < Order.size(); ++i) {
        const int32_t Levels = Found.Resources[i].Levels;
        CHECK_GE(Levels, 0);
        if (Blueprint == "village" && Levels > 0) {
          CHECK_EQ(Levels, kNoLevelCap);
        }
        (Levels > 0 ? Had : Lacked)[i] = true;
      }
    }
    CHECK_FALSE(Order.empty());
    std::vector<std::string> Unique = Order;
    std::sort(Unique.begin(), Unique.end());
    CHECK(std::adjacent_find(Unique.begin(), Unique.end()) == Unique.end());
    // each is somewhere, and nowhere has them all
    CHECK(std::find(Had.begin(), Had.end(), false) == Had.end());
    CHECK(std::find(Lacked.begin(), Lacked.end(), false) == Lacked.end());
  }
}

TEST_CASE("PreviewRoadCommand - near a village of the player's the road goes "
          "to it, from less far than to a city, and past that, or to another "
          "player's, where it was asked") {
  GameWorld World;
  World.FoundCity();
  uint32_t Site = InvalidTileID;
  for (const uint32_t Tile : TilesAround(World.G, World.Home, 20)) {
    if (World.G.GetTile(Tile).GetBiome() == BiomeType::Plains &&
        World.Ask("village", Tile).Valid()) {
      Site = Tile;
      break;
    }
  }
  REQUIRE_NE(Site, InvalidTileID);
  const Vec3 At = World.G.GetTileSurfacePosition(Site);
  World.Factory.Apply(FoundVillageCommand(kMe, At, "farm"));
  const std::vector<entt::entity> Villages =
      VillagesOf(World.Registry, World.City);
  REQUIRE_EQ(Villages.size(), 1u);

  std::vector<UpdatePathPreviewEvent> Lines;
  std::vector<RoadQuoteEvent> Quotes;
  World.Render.Bus.Subscribe<UpdatePathPreviewEvent>(
      [&Lines](const UpdatePathPreviewEvent& E) { Lines.push_back(E); });
  World.PlayerBus.Subscribe<RoadQuoteEvent>(
      [&Quotes](const RoadQuoteEvent& E) { Quotes.push_back(E); });
  const auto EndOf = [&](const Vec3& To) {
    Lines.clear();
    Quotes.clear();
    World.Factory.Apply(PreviewRoadCommand(kMe, To));
    while (World.Factory.HasLocalWork()) World.Factory.ApplyLocalCommands();
    World.Render.Queue.Dispatch();
    World.PlayerInbox.Dispatch();
    REQUIRE_EQ(Lines.size(), 1u);
    REQUIRE_EQ(Quotes.size(), 1u);
    CHECK_EQ(Quotes[0].Position, To);
    CHECK_EQ(Quotes[0].Valid, Lines[0].Visible);
    REQUIRE(Lines[0].Visible);
    return Lines[0].Points.back();
  };

  const float Radius = World.G.GetRadius();
  int Snapped = 0;
  int CityOnly = 0;
  for (const uint32_t Tile : TilesAround(World.G, Site, 4)) {
    const Vec3 To = World.G.GetTileSurfacePosition(Tile);
    if (Tile == Site || Tile == World.Home) continue;
    const float Away = (To - At).Length();
    const bool Near = Away <= Radius * kRoadVillageSnapFraction;
    CHECK(EndOf(To) == (Near ? At : To));
    Snapped += Near;
    CityOnly += !Near && Away <= Radius * kRoadSnapFraction;
  }
  CHECK_GT(Snapped, 0);
  CHECK_GT(CityOnly, 0);

  // the city lays all of it, as the village can't
  const Vec3 Beside = World.G.GetTileSurfacePosition(
      World.G.GetTile(Site).GetNeighbor(0));
  World.Factory.Apply(BuildRoadCommand(kMe, Beside));
  const auto& Orders =
      World.Registry.get<CityRoadsComponent>(World.City).Orders;
  REQUIRE_EQ(Orders.size(), 1u);
  CHECK_EQ(Orders.front().Path.back(), Site);
  CHECK_FALSE(Orders.front().Joins);

  World.Registry.get<OwnershipComponent>(Villages[0]).PlayerID = kMe + 1;
  CHECK(EndOf(Beside) == Beside);
}

// ----------------------------------------------------------- the drawing

TEST_CASE("Settlement preview - each player's is drawn from its rings and "
          "houses, half transparent, until it is taken away") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  const int Mine = NextTestThread();
  const int Theirs = NextTestThread();
  const CityLayout Inner =
      LayOutCity(kThere, Vec3::UnitY(), 0.01f, 0, nullptr);
  const CityLayout Outer =
      LayOutCity(kThere, Vec3::UnitY(), 0.02f, 3, nullptr);
  UpdateSettlementPreviewEvent Shown(Mine);
  Shown.Valid = true;
  Shown.Rings = {Inner.Outline, Outer.Outline};
  Shown.Houses = Outer.Houses;
  Shown.HouseMesh = "house.gltf";
  Shown.Caption = "Plains, coastal";
  RS.RenderQueue->Enqueue(Shown);
  RS.RenderQueue->Dispatch();
  const SettlementPreviewObject* Drawn = TestScene().GetSettlementPreview(Mine);
  REQUIRE(Drawn != nullptr);
  CHECK(Drawn->Valid);
  CHECK_EQ(Drawn->Ground.size(), (Inner.Outline.size() - 1) * 6);
  CHECK_EQ(Drawn->Houses.size(), 3u);
  const UnitBanner Banner = PreviewBanner(Mine, *Drawn);
  CHECK_EQ(Banner.Caption, "Plains, coastal");
  CHECK_EQ(Banner.Position, Inner.Outline[0].Position);
  REQUIRE_EQ(Banner.Clears.size(), Outer.Outline.size());
  CHECK_EQ(Banner.Clears[0], Outer.Outline[0].Position);
  CHECK_EQ(Banner.ShownTo, Mine);
  CHECK(TestScene().GetSettlementPreview(Theirs) == nullptr);
  CHECK_EQ(SceneColours::kPlacementValid.A, 0.5f);
  CHECK_EQ(SceneColours::kPlacementInvalid.A, 0.5f);

  // the next replaces it, and another player's hide leaves it alone
  Shown.Valid = false;
  RS.RenderQueue->Enqueue(Shown);
  RS.RenderQueue->Enqueue(UpdateSettlementPreviewEvent(Theirs));
  RS.RenderQueue->Dispatch();
  Drawn = TestScene().GetSettlementPreview(Mine);
  REQUIRE(Drawn != nullptr);
  CHECK_FALSE(Drawn->Valid);
  CHECK_EQ(Drawn->Houses.size(), 3u);

  RS.RenderQueue->Enqueue(UpdateSettlementPreviewEvent(Mine));
  RS.RenderQueue->Dispatch();
  CHECK(TestScene().GetSettlementPreview(Mine) == nullptr);
}
