// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include <entt/entt.hpp>

#include "TestThreadIds.h"
#include "DetachedRenderQueue.h"
#include "TestGlobe.h"
#include "TestPlayerInbox.h"
#include "TestResources.h"
#include "engine/core/ErrorReporter.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/input/InputCommand.h"
#include "engine/input/SharedInputEvent.h"
#include "net/CommandCodec.h"
#include "engine/render/RenderSystem.h"
#include "sim/CityBuildings.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/ECSHelper.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/Treasury.h"
#include "sim/WorldEvent.h"
#include "ui/CityManagementTab.h"
#include "engine/ui/OverlayController.h"
#include "engine/ui/OverlayName.h"
#include "ui/ScreenLayout.h"
#include "engine/ui/UiStyle.h"

// a city's buildings: how the land round it caps them, how its people fill
// their places in order, what the filled ones bring in and the security they
// keep, how a blueprint sets them, and the BUILDINGS window

namespace {
constexpr std::size_t kForest = static_cast<std::size_t>(BiomeType::Forest);
constexpr auto kMountain = static_cast<std::size_t>(BiomeType::Mountain);
constexpr auto kPeasants = static_cast<std::size_t>(SocialClass::Peasants);
constexpr auto kSkilled = static_cast<std::size_t>(SocialClass::Skilled);
constexpr auto kGarrison = static_cast<std::size_t>(SocialClass::Garrison);
// a minute of 0.05 second ticks
constexpr int kTicksPerMinute = 1200;

BuildingSpec Building(const char* Name, std::size_t Class) {
  BuildingSpec Spec;
  Spec.Name = Name;
  Spec.Label = Name;
  Spec.Staff[Class] = 1;
  // as a blueprint reads it: a rate for every good, if only none
  Spec.PerMinute = Spec.Inputs = Spec.Upkeep = Rates();
  return Spec;
}

// 4 levels of guard post, then a lumber camp allowing 8 levels a forest tile
// and a mine 8 a mountain tile, each starting at its cap and each level
// employing a head. a lumberjack cuts a wood a minute, a miner half an iron,
// a guard keeps 3 security
BuildingsSpec TestSpec() {
  BuildingsSpec Spec;
  Spec.Rings = 1;
  Spec.LandStart = 100;
  BuildingSpec Guard = Building("guard", kGarrison);
  Guard.Levels = 4;
  Guard.Security = 3;
  BuildingSpec Lumberjack = Building("lumberjack", kPeasants);
  Lumberjack.Land[kForest] = 800;
  Lumberjack.PerMinute = Rates({{kWood, 100}});
  BuildingSpec Miner = Building("miner", kPeasants);
  Miner.Land[kMountain] = 800;
  Miner.PerMinute = Rates({{kIron, 50}});
  Spec.Buildings = {Guard, Lumberjack, Miner};
  return Spec;
}

BiomeCounts Land(int32_t Forest, int32_t Mountain) {
  BiomeCounts Counts{};
  Counts[kForest] = Forest;
  Counts[kMountain] = Mountain;
  return Counts;
}

ClassCounts Heads(int32_t Peasants, int32_t Garrison) {
  ClassCounts Counts{};
  Counts[kPeasants] = Peasants;
  Counts[kGarrison] = Garrison;
  return Counts;
}

// a city of Peasants and Garrison heads with TestSpec's buildings on Tiles
entt::entity City(entt::registry* Registry, int32_t Peasants,
                  int32_t Garrison, const BiomeCounts& Tiles) {
  // placed, as every city is, so the state hash sees it
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Vec3::UnitY(), Vec3::UnitY());
  CityPopulationComponent People;
  People.Heads = Heads(Peasants, Garrison);
  Registry->emplace<CityPopulationComponent>(Entity, People);
  Registry->emplace<CityStockComponent>(Entity, StartingStock(TestGoods()));
  Registry->emplace<CityBuildingsComponent>(
      Entity, StartingBuildings(TestSpec(), Tiles));
  return Entity;
}

void Work(entt::registry* Registry, int Ticks) {
  for (int i = 0; i < Ticks; ++i) {
    WorkBuildings(Registry);
  }
}

// TestSpec as a blueprint's JSON
std::string TestBuildings() {
  return R"(, "buildings": { "rings": 1, "land_start": 100, "list": [
      { "name": "guard", "label": "guard", "staff": { "garrison": 1 },
        "levels": 4, "security": 3 },
      { "name": "lumberjack", "label": "lumberjack",
        "staff": { "peasants": 1 }, "land": { "Forest": 8 },
        "per_minute": { "wood": 1 } },
      { "name": "miner", "label": "miner", "staff": { "peasants": 1 },
        "land": { "Mountain": 8 }, "per_minute": { "iron": 0.5 } } ] })";
}

// a catalogue with one city with Buildings (JSON), or the reason it was
// refused
std::optional<EntityCatalogue> CatalogueWith(const std::string& Buildings,
                                             std::string* Why,
                                             const char* Archetype = "city") {
  const std::string Stats =
      std::string(Archetype) == "city"
          ? R"("units_per_minute": 0, "population": { "start": 100,
      "seconds_per_person": 10, "mix": { "peasants": 75,
      "garrison": 25 } })"
          : R"("mesh": "unit.gltf", "health": 1, "range": 0, "power": 0,
      "speed": 1)";
  const std::string Json = R"({ "destroy_label": "DES", )" +
                           TestGoodsJson() + R"(
    "found_without_selection": [ "town" ],
    "blueprints": [ { "name": "town", "label": "TOWN", "archetype": ")" +
                           std::string(Archetype) + R"(",
      "biomes": [ "Plains", "Forest", "Mountain" ],
      "pick_radius": 0.02, "pick_height": 0.03, )" + Stats + Buildings +
                           "} ] }";
  return EntityCatalogue::Parse(Json, Why);
}

std::string Refusal(const std::string& Buildings,
                    const char* Archetype = "city") {
  std::string Why;
  CHECK_FALSE(CatalogueWith(Buildings, &Why, Archetype).has_value());
  return Why;
}

// buildings of just Building (JSON)
std::string Only(const std::string& Building) {
  return R"(, "buildings": { "rings": 1, "list": [ )" + Building + " ] }";
}

bool Says(const std::string& Why, const std::string& Part) {
  const bool Found = Why.find(Part) != std::string::npos;
  if (!Found) MESSAGE(Why);
  return Found;
}

// a simulation founding towns with TestBuildings, with player 1's inbox and
// no renderer, on the test globe or none
struct TownWorld {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory;
  TestPlayerInbox Inbox;

  explicit TownWorld(const Globe* World = nullptr)
      : Factory(&Registry, &Reporter, {&NoRenderer.Queue, World}) {
    std::string Why;
    const std::optional<EntityCatalogue> Catalogue =
        CatalogueWith(TestBuildings(), &Why);
    REQUIRE_MESSAGE(Catalogue.has_value(), Why);
    Factory.SetCatalogue(*Catalogue);
    Inbox.RegisterWith(&Factory, 1);
  }

  entt::entity Found(const Vec3& At) {
    SpawnBlueprintCommand Town("town", "n", "e", At, At.Normalised(),
                               BiomeType::Plains, 1);
    const entt::entity Entity = Factory.SpawnFromBlueprint(Town);
    const bool Placed = Entity != entt::null;
    REQUIRE(Placed);
    return Entity;
  }

  CityBuildingsComponent& Buildings(entt::entity Town) {
    return Registry.get<CityBuildingsComponent>(Town);
  }

  void Select(entt::entity Entity) {
    const Vec3 Above =
        Registry.get<TransformComponent>(Entity).Position + Vec3::UnitY();
    Factory.Apply(
        SelectAtCursorCommand(1, SimRay(Above, -Vec3::UnitY()), false));
    Inbox.TakeSelectionResults();
  }
};

// ---------------------------------------------------------------- the UI

OverlayController& Overlays() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  return *RS.GetOverlayController();
}

int NextThreadNumber() {
  return NextTestThread();
}

// a tab wired to an instance's inbox as GameInstance wires it, its buttons
// pressed as the main thread presses them
struct BuildingsWorld {
  int Thread = NextThreadNumber();
  EventBus Bus;
  EventQueue Inbox{&Bus};
  CityManagementTab Tab{Thread};
  // the buildings funded, in order
  std::vector<std::string> Funded;
  std::vector<std::string> Bought;
  std::vector<std::string> Opened;

  BuildingsWorld() {
    Tab.Listen(
        Bus, &Inbox, nullptr, {},
        [this](const std::string& Building) { Funded.push_back(Building); },
        [this](const std::string& Building) { Bought.push_back(Building); },
        [this](const std::string& Building) { Opened.push_back(Building); });
  }

  const UiElement& Find(const std::string& Name) const {
    const UiElement* Found =
        Overlays().GetModel().Find(Name + "_" + std::to_string(Thread));
    REQUIRE(Found != nullptr);
    return *Found;
  }

  void Press(const std::string& Name) {
    const UiElement& Box = Find(Name);
    const float X = Box.Left + Box.Width * 0.5f;
    const float Y = Box.Top + Box.Height * 0.5f;
    OverlayController& Control = Overlays();
    Control.OverlayPressedCheck(PressActionCommand(
        ActionContext(X, Y, true, Thread, nullptr), false));
    Control.OverlayPressedCheck(PressActionCommand(
        ActionContext(X, Y, false, Thread, nullptr), true));
    Inbox.Dispatch();
  }
};

// three buildings, and 25 peasants and 7 nobles out of work
CityBuildingsEvent Report(int32_t Security) {
  ClassCounts Idle{};
  Idle[kPeasants] = 25;
  Idle[static_cast<std::size_t>(SocialClass::Noble)] = 7;
  return CityBuildingsEvent({{"Guard post", 2, 10, 10},
                             {"Hunting lodge", 3, 15, 12},
                             {"Mine", 10, 50, 0}},
                            Idle, Security);
}
}  // namespace

// ------------------------------------------------------ the game's city

TEST_CASE("Buildings - the game's city has guard posts and hunting lodges "
          "for its garrison, makers for its skilled, and camps, mines, farms "
          "and the like for its peasants, capped by the land") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const BuildingsSpec& Spec = Game->Find("city")->Buildings;
  CHECK_GT(Spec.Rings, 0);
  const auto Index = [&Spec](const std::string& Name) {
    for (std::size_t i = 0; i < Spec.Buildings.size(); ++i) {
      if (Spec.Buildings[i].Name == Name) return i;
    }
    FAIL("no " << Name);
    return std::size_t{0};
  };
  const auto Good = [&Game](const char* Key) {
    const std::optional<std::size_t> Found =
        FindResource(Game->Resources(), Key);
    REQUIRE_MESSAGE(Found.has_value(), Key);
    return *Found;
  };
  struct Expected {
    const char* Name;
    std::size_t Class;
    bool Land;
    const char* Makes;
  };
  for (const Expected& Each : std::vector<Expected>{
           {"guard_post", kGarrison, false, nullptr},
           {"hunting_lodge", kGarrison, true, "meat"},
           {"toolmaker", kSkilled, false, "tools"},
           {"bakery", kSkilled, false, "bread"},
           {"lumber_camp", kPeasants, true, "wood"},
           {"mine", kPeasants, true, "iron"},
           {"quarry", kPeasants, true, "stone"},
           {"farm", kPeasants, true, "grain"}}) {
    CAPTURE(Each.Name);
    const BuildingSpec& Building = Spec.Buildings[Index(Each.Name)];
    CHECK_GT(Building.Staff[Each.Class], 0);
    CHECK_EQ(Building.IsLand(), Each.Land);
    if (Each.Makes != nullptr) {
      CHECK_GT(Building.PerMinute[Good(Each.Makes)], 0);
    }
  }
  CHECK_GT(Spec.Buildings[Index("guard_post")].Security, 0);
  // a port needs only a shore, with no cap on its levels
  const BuildingSpec& Port = Spec.Buildings[Index("port")];
  CHECK(Port.Coastal);
  CHECK(Port.Trades());
  CHECK_FALSE(Port.IsLand());

  // every land a city can stand on but ocean gives it land buildings, and
  // forest more lumber camps than mountain, which gives more mines
  for (std::size_t b = 0; b < kBiomeCount; ++b) {
    if (b == static_cast<std::size_t>(BiomeType::Ocean)) continue;
    BiomeCounts All{};
    All[b] = 19;
    const CityBuildingsComponent City = StartingBuildings(Spec, All);
    int32_t OnLand = 0;
    for (std::size_t i = 0; i < City.Levels.size(); ++i) {
      if (Spec.Buildings[i].IsLand()) OnLand += City.Levels[i];
    }
    CHECK_MESSAGE(OnLand > 0, b);
  }
  const CityBuildingsComponent Woods = StartingBuildings(Spec, Land(19, 0));
  const CityBuildingsComponent Peaks = StartingBuildings(Spec, Land(0, 19));
  const std::size_t Camp = Index("lumber_camp");
  const std::size_t Mine = Index("mine");
  CHECK_GT(Woods.MaxLevels[Camp], Peaks.MaxLevels[Camp]);
  CHECK_GT(Peaks.MaxLevels[Mine], Woods.MaxLevels[Mine]);
}

TEST_CASE("Buildings - the game's chains work through: farms grow grain, "
          "a mill grinds it and a bakery bakes it, and wool becomes clothes") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const EntityBlueprint& Blueprint = *Game->Find("city");
  entt::registry Registry;
  const entt::entity Town = Registry.create();
  Registry.emplace<TransformComponent>(Town, Vec3::UnitY(), Vec3::UnitY());
  // plenty of hands, on plains, with the game's needs and the money to
  // buy them, which is what draws workers down each chain
  CityPopulationComponent People = StartingPopulation(Blueprint.Population);
  People.Heads[kPeasants] = 200;
  People.Heads[kSkilled] = 100;
  People.Savings.fill(kRich);
  Registry.emplace<CityPopulationComponent>(Town, People);
  // with nothing in stock, so what is wanted is dear at once
  Registry.emplace<CityStockComponent>(
      Town, StartingStock(Game->Resources(), Blueprint.Storage));
  BiomeCounts Plains{};
  Plains[static_cast<std::size_t>(BiomeType::Plains)] = 19;
  CityBuildingsComponent Starting =
      StartingBuildings(Blueprint.Buildings, Plains);
  // the weavers and tailors are built by investors, not at founding
  for (std::size_t i = 0; i < Starting.Buildings.size(); ++i) {
    const std::string& Name = Starting.Buildings[i].Name;
    if (Name == "weaver" || Name == "tailor") Starting.Levels[i] = 1;
  }
  Registry.emplace<CityBuildingsComponent>(Town, std::move(Starting));
  // each good of the chains made at some point in three minutes
  const CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  std::vector<bool> Made(Game->Resources().size(), false);
  for (int Tick = 0; Tick < 3 * 1200; ++Tick) {
    WorkBuildings(&Registry);
    for (std::size_t r = 0; r < Made.size(); ++r) {
      Made[r] = Made[r] || Stock.Supply[r] > 0;
    }
  }
  for (const char* Key : {"grain", "flour", "bread", "wool", "cloth",
                          "clothes"}) {
    const std::string Name = Key;
    CAPTURE(Name);
    const std::optional<std::size_t> Good =
        FindResource(Game->Resources(), Key);
    REQUIRE(Good.has_value());
    CHECK(Made[*Good]);
  }
}

// ------------------------------------------------------------- filling

TEST_CASE("Buildings - each class fills the places its buildings have for "
          "it in order, the earlier first, and the rest stay idle") {
  CityBuildingsComponent City = StartingBuildings(TestSpec(), Land(1, 1));
  REQUIRE_EQ(City.Levels, std::vector<int32_t>{4, 8, 8});
  CHECK_EQ(City.Filled, std::vector<int32_t>{0, 0, 0});

  FillBuildings(&City, Heads(10, 2));
  CHECK_EQ(City.Filled, std::vector<int32_t>{2, 8, 2});
  FillBuildings(&City, Heads(50, 50));
  CHECK_EQ(City.Filled, std::vector<int32_t>{4, 8, 8});
  CHECK_EQ(City.Idle, Heads(34, 46));
  // and empty again as people go
  FillBuildings(&City, Heads(0, 0));
  CHECK_EQ(City.Filled, std::vector<int32_t>{0, 0, 0});
  FillBuildings(&City, Heads(-7, -1));
  CHECK_EQ(City.Filled, std::vector<int32_t>{0, 0, 0});
  // a class no building employs is all idle
  ClassCounts Nobles = Heads(0, 0);
  Nobles[static_cast<std::size_t>(SocialClass::Noble)] = 5;
  FillBuildings(&City, Nobles);
  CHECK_EQ(City.Idle, Nobles);
}

TEST_CASE("Buildings - a level employing several classes takes each from "
          "its own, and works with whoever it gets") {
  BuildingsSpec Spec;
  BuildingSpec Smithy = Building("smithy", kPeasants);
  Smithy.Staff[kPeasants] = 2;
  Smithy.Staff[kSkilled] = 1;
  Smithy.Levels = 3;
  Spec.Buildings = {Smithy};
  CityBuildingsComponent City = StartingBuildings(Spec, {});
  CHECK_EQ(City.Places(0), 9);
  CHECK_EQ(City.Places(0, kPeasants), 6);
  CHECK_EQ(City.Places(0, kSkilled), 3);
  ClassCounts People = Heads(10, 0);
  People[kSkilled] = 1;
  FillBuildings(&City, People);
  CHECK_EQ(City.Filled[0], 7);
  CHECK_EQ(City.Idle[kPeasants], 4);
  CHECK_EQ(City.Idle[kSkilled], 0);
}

TEST_CASE("Buildings - a city's security is what its filled guards keep") {
  CityBuildingsComponent City = StartingBuildings(TestSpec(), Land(1, 1));
  FillBuildings(&City, Heads(100, 3));
  CHECK_EQ(City.Security, 9);
  FillBuildings(&City, Heads(100, 100));
  CHECK_EQ(City.Security, 12);
  FillBuildings(&City, Heads(100, 0));
  CHECK_EQ(City.Security, 0);
}

TEST_CASE("Buildings - workers fill buildings in order of what a worker's "
          "work is worth, what it makes less what it uses up, and in list "
          "order on a tie") {
  CityBuildingsComponent City = StartingBuildings(TestSpec(), Land(1, 1));
  CHECK_EQ(City.Order, std::vector<int32_t>{0, 1, 2});
  // a lumberjack's wood is worth 100 x 10, a miner's iron 50 x 25
  RankBuildings(&City, Rates({{kWood, 10}, {kIron, 25}}));
  CHECK_EQ(City.Order, std::vector<int32_t>{2, 1, 0});
  FillBuildings(&City, Heads(10, 0));
  CHECK_EQ(City.Filled, std::vector<int32_t>{0, 2, 8});

  // nothing priced: all worth the same, in list order
  RankBuildings(&City, Rates());
  CHECK_EQ(City.Order, std::vector<int32_t>{0, 1, 2});
  RankBuildings(&City, {});
  CHECK_EQ(City.Order, std::vector<int32_t>{0, 1, 2});

  // a miner's half an iron at 25 is worth 1250, a smith's 0.25 tools at 60
  // less its half an iron 250, and a lumberjack's wood at 3 is 300 - but at
  // 2 only 200
  BuildingsSpec Spec = TestSpec();
  BuildingSpec Smith = Building("smith", kPeasants);
  Smith.Levels = 2;
  Smith.Inputs = Rates({{kIron, 50}});
  Smith.PerMinute = Rates({{kTools, 25}});
  Spec.Buildings.push_back(Smith);
  CityBuildingsComponent Smiths = StartingBuildings(Spec, Land(1, 0));
  RankBuildings(&Smiths, Rates({{kWood, 3}, {kIron, 25}, {kTools, 60}}));
  CHECK_EQ(Smiths.Order, std::vector<int32_t>{2, 1, 3, 0});
  RankBuildings(&Smiths, Rates({{kWood, 2}, {kIron, 25}, {kTools, 60}}));
  CHECK_EQ(Smiths.Order, std::vector<int32_t>{2, 3, 1, 0});
}

TEST_CASE("Buildings - a city ranks its buildings by its market's prices "
          "every 30 seconds, and its workers follow") {
  entt::registry Registry;
  const entt::entity Town = City(&Registry, 10, 0, Land(1, 1));
  CityBuildingsComponent& Buildings =
      Registry.get<CityBuildingsComponent>(Town);
  // ranked on the first tick, at prices that favour wood
  Registry.get<CityStockComponent>(Town).Prices[kWood] = 30;
  Work(&Registry, 1);
  CHECK_EQ(Buildings.Filled, std::vector<int32_t>{0, 8, 2});
  CHECK_EQ(Buildings.TicksToRank, 600);
  Work(&Registry, 599);
  CHECK_EQ(Buildings.Filled, std::vector<int32_t>{0, 8, 2});
  // wood and iron nobody wants are as cheap as they get, 2 and 6: a miner's
  // half an iron is worth more than a lumberjack's wood
  Work(&Registry, 1);
  CHECK_EQ(Buildings.Filled, std::vector<int32_t>{0, 2, 8});
  CHECK_EQ(Buildings.TicksToRank, 600);
}

// -------------------------------------------------------------- working

TEST_CASE("Buildings - a filled place brings in its goods a minute, in "
          "exactly a minute, and an empty one nothing") {
  entt::registry Registry;
  // 8 lumberjacks, one a wood a minute, and no miners
  const entt::entity Town = City(&Registry, 8, 4, Land(1, 0));
  Work(&Registry, kTicksPerMinute - 1);
  const ResourceCounts& Stock = Registry.get<CityStockComponent>(Town).Stock;
  CHECK_EQ(Stock[kWood], 7);
  Work(&Registry, 1);
  CHECK_EQ(Stock[kWood], 8);
  CHECK_EQ(Stock[kIron], 0);
  CHECK_EQ(Registry.get<CityBuildingsComponent>(Town).Security, 12);
}

TEST_CASE("Buildings - workers bring in goods only from the places they "
          "fill") {
  entt::registry Registry;
  // 8 lumberjacks, and 8 more with no mine to work in
  const entt::entity Town = City(&Registry, 16, 0, Land(1, 0));
  Work(&Registry, kTicksPerMinute * 3);
  const ResourceCounts& Stock = Registry.get<CityStockComponent>(Town).Stock;
  CHECK_EQ(Stock[kWood], 24);
  CHECK_EQ(Stock[kIron], 0);
  CHECK_EQ(Registry.get<CityBuildingsComponent>(Town).Idle[kPeasants], 8);
  CHECK_EQ(Stock[kMeat], 0);
}

TEST_CASE("Buildings - a city with no people, or no land for its buildings, "
          "brings in nothing") {
  entt::registry Registry;
  const entt::entity Empty = City(&Registry, 0, 0, Land(1, 1));
  const entt::entity Landless = City(&Registry, 100, 100, Land(0, 0));
  Work(&Registry, kTicksPerMinute * 2);
  CHECK_EQ(Registry.get<CityStockComponent>(Empty).Stock, Rates());
  CHECK_EQ(Registry.get<CityStockComponent>(Landless).Stock, Rates());
}

TEST_CASE("Buildings - a stock that can hold no more stays full") {
  entt::registry Registry;
  const entt::entity Town = City(&Registry, 100, 0, Land(1, 0));
  ResourceCounts& Stock = Registry.get<CityStockComponent>(Town).Stock;
  Stock[kWood] = std::numeric_limits<int32_t>::max() - 1;
  Work(&Registry, kTicksPerMinute);
  CHECK_EQ(Stock[kWood], std::numeric_limits<int32_t>::max());
}

TEST_CASE("Buildings - two simulations work alike, and the state hash sees "
          "every place filled, every level and every tick of work") {
  entt::registry A;
  entt::registry B;
  City(&A, 40, 25, Land(4, 3));
  City(&B, 40, 25, Land(4, 3));
  const uint64_t Before = HashSimulation(A);
  CHECK_EQ(Before, HashSimulation(B));
  Work(&A, 1);
  CHECK_NE(HashSimulation(A), Before);
  Work(&A, 2999);
  Work(&B, 3000);
  CHECK_EQ(HashSimulation(A), HashSimulation(B));

  const entt::entity Town = B.view<CityBuildingsComponent>().front();
  const uint64_t Worked = HashSimulation(B);
  B.get<CityBuildingsComponent>(Town).Filled[0] = 0;
  CHECK_NE(HashSimulation(B), Worked);
  const uint64_t Unfilled = HashSimulation(B);
  AddLevels(&B.get<CityBuildingsComponent>(Town), "guard", 1);
  CHECK_NE(HashSimulation(B), Unfilled);
}

// ------------------------------------------------------------ blueprints

TEST_CASE("Buildings - a city founded on the globe caps its land buildings "
          "by the land round where it stands") {
  const Globe& World = TestGlobe();
  TownWorld Towns(&World);
  const Vec3 At = World.GetTile(0).GetCenter() * World.GetRadius();
  const entt::entity Town = Towns.Found(At);
  BuildingsSpec Spec = TestSpec();
  Spec.Buildings[0].HasLevels = true;
  const CityBuildingsComponent Expected =
      StartingBuildings(Spec, LandAround(World, 0, 1));
  CHECK_EQ(Towns.Buildings(Town).Levels, Expected.Levels);
  CHECK_EQ(Towns.Buildings(Town).MaxLevels, Expected.MaxLevels);
  CHECK_EQ(Towns.Buildings(Town).Buildings, Spec.Buildings);
}

TEST_CASE("Buildings - a city founded with no globe has no land for its "
          "land buildings") {
  TownWorld Towns;
  const entt::entity Town = Towns.Found(Vec3(0.f, 1.f, 0.f));
  CHECK_EQ(Towns.Buildings(Town).Levels, std::vector<int32_t>{4, 0, 0});
}

TEST_CASE("Buildings - a blueprint's buildings are read in order, goods to "
          "the hundredth, and a blueprint without them has none") {
  std::string Why;
  const std::optional<EntityCatalogue> Catalogue =
      CatalogueWith(TestBuildings(), &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  const BuildingsSpec& Spec = Catalogue->Find("town")->Buildings;
  CHECK_EQ(Spec.Rings, 1);
  CHECK_EQ(Spec.LandStart, 100);
  CHECK_EQ(Spec.WithoutUpkeep, 100);
  BuildingsSpec Expected = TestSpec();
  Expected.Buildings[0].HasLevels = true;
  CHECK_EQ(Spec.Buildings, Expected.Buildings);

  const std::optional<EntityCatalogue> Bare = CatalogueWith("", &Why);
  REQUIRE_MESSAGE(Bare.has_value(), Why);
  CHECK(Bare->Find("town")->Buildings.Buildings.empty());
}

TEST_CASE("Buildings - a blueprint's buildings are refused when they can't "
          "be used") {
  const std::string Fine =
      R"({ "name": "g", "label": "G", "staff": { "garrison": 1 },
      "levels": 1 })";
  CHECK(Says(Refusal(R"(, "buildings": 3)"), "not an object"));
  CHECK(Says(Refusal(R"(, "buildings": { "list": [] })"), "rings"));
  CHECK(Says(Refusal(R"(, "buildings": { "rings": 9, "list": [] })"),
             "\"rings\" is not 0 to 8"));
  CHECK(Says(Refusal(R"(, "buildings": { "rings": 1, "without_upkeep": -1,
      "list": [] })"),
             "without_upkeep"));
  CHECK(Says(Refusal(R"(, "buildings": { "rings": 1 })"), "\"list\""));
  CHECK(Says(Refusal(Only("4")), "not an object"));
  CHECK(Says(Refusal(Only(R"({ "label": "G", "staff": { "garrison": 1 },
      "levels": 1 })")),
             "name"));
  CHECK(Says(Refusal(Only(R"({ "name": "", "label": "G",
      "staff": { "garrison": 1 }, "levels": 1 })")),
             "empty name"));
  CHECK(Says(Refusal(Only(R"({ "name": "g", "label": "G",
      "staff": { "garrison": 1 }, "levels": 1,
      "per_minute": { "gold": 1 } })")),
             "gold"));
  CHECK(Says(Refusal(Only(R"({ "name": "g", "label": "G",
      "staff": { "garrison": 1 }, "levels": 1,
      "per_minute": { "wood": 101 } })")),
             "out of range"));
  CHECK(Says(Refusal(Only(R"({ "name": "g", "label": "G",
      "staff": { "garrison": 1 }, "land": { "Forest": -1 } })")),
             "out of range"));
  CHECK(Says(Refusal(Only(R"({ "name": "g", "label": "G",
      "staff": { "garrison": 1 }, "land": { "Forest": "lots" } })")),
             "wrong type"));
  CHECK(Says(Refusal(Only(R"({ "name": "g", "label": "G",
      "staff": { "garrison": 1 }, "levels": 1, "security": -1 })")),
             "security"));
  CHECK(Says(Refusal(Only(Fine + ", " + Fine)), "two called"));
  CHECK(Says(Refusal(TestBuildings(), "unit"), "only a city has buildings"));
}

TEST_CASE("Buildings - a city's buildings go over the wire with its "
          "command") {
  SpawnCityCommand City("n", "", "e", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
                        {BiomeType::Plains}, 30, 2);
  City.Buildings = TestSpec();
  City.Buildings.WithoutUpkeep = 40;
  std::vector<uint8_t> Wire;
  CommandCodec::Encode(QueuedCommand{1, 2, 0, City}, &Wire);
  size_t Offset = 0;
  const std::optional<QueuedCommand> Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  const BuildingsSpec& Spec =
      std::get<SpawnCityCommand>(Got->Command).Buildings;
  CHECK_EQ(Spec.Rings, 1);
  CHECK_EQ(Spec.LandStart, 100);
  CHECK_EQ(Spec.WithoutUpkeep, 40);
  CHECK_EQ(Spec.Buildings, TestSpec().Buildings);

  // buildings cut off on the wire are no command at all
  Wire.resize(Wire.size() / 2);
  Offset = 0;
  CHECK_FALSE(CommandCodec::Decode(Wire, &Offset).has_value());
}

// ------------------------------------------------- reporting to the player

TEST_CASE("Buildings - the player is sent their selected city's buildings "
          "and security, again only once they change, and nothing with no "
          "city selected") {
  TownWorld Towns;
  const entt::entity Town = Towns.Found(Vec3(0.f, 1.f, 0.f));
  Towns.Factory.SendCityBuildings();
  CHECK(Towns.Inbox.TakeBuildings().empty());

  Towns.Select(Town);
  Towns.Factory.SendCityBuildings();
  std::vector<CityBuildingsEvent> Sent = Towns.Inbox.TakeBuildings();
  REQUIRE_EQ(Sent.size(), 1);
  // each building's label, level, places and filled
  const std::vector<std::vector<int32_t>> Expected = {
      {4, 4, 0}, {0, 0, 0}, {0, 0, 0}};
  const std::vector<std::string> Labels = {"guard", "lumberjack", "miner"};
  REQUIRE_EQ(Sent[0].Buildings.size(), Expected.size());
  for (std::size_t i = 0; i < Expected.size(); ++i) {
    const BuildingReport& Got = Sent[0].Buildings[i];
    CHECK_EQ(Got.Label, Labels[i]);
    CHECK_EQ(std::vector<int32_t>{Got.Level, Got.Places, Got.Filled},
             Expected[i]);
  }
  CHECK_EQ(Sent[0].Idle, ClassCounts{});
  CHECK_EQ(Sent[0].Security, 0);
  Towns.Factory.SendCityBuildings();
  CHECK(Towns.Inbox.TakeBuildings().empty());

  FillBuildings(&Towns.Buildings(Town), Heads(3, 2));
  Towns.Factory.SendCityBuildings();
  Sent = Towns.Inbox.TakeBuildings();
  REQUIRE_EQ(Sent.size(), 1);
  CHECK_EQ(Sent[0].Buildings[0].Filled, 2);
  CHECK_EQ(Sent[0].Idle[kPeasants], 3);
  CHECK_EQ(Sent[0].Security, 6);

  Towns.Factory.Apply(ClearSelectionCommand(1));
  Towns.Inbox.TakeSelectionResults();
  FillBuildings(&Towns.Buildings(Town), Heads(0, 3));
  Towns.Factory.SendCityBuildings();
  CHECK(Towns.Inbox.TakeBuildings().empty());
}

TEST_CASE("Buildings - a building is reported as being built by investors "
          "only while a level of it is queued with a private funder") {
  TownWorld Towns;
  const entt::entity Town = Towns.Found(Vec3(0.f, 1.f, 0.f));
  Towns.Select(Town);
  // what the player is told of building i: nothing new is sent while the
  // report is as it was, so the last one stands
  std::vector<bool> Told(3, false);
  const auto Investing = [&Towns, &Told](std::size_t i) {
    Towns.Factory.SendCityBuildings();
    for (const CityBuildingsEvent& Sent : Towns.Inbox.TakeBuildings()) {
      for (std::size_t b = 0; b < Told.size(); ++b) {
        Told[b] = Sent.Buildings[b].Investing;
      }
    }
    return Told[i];
  };
  CHECK_FALSE(Investing(1));

  // the state's own level is not investors'
  CityBuildingsComponent& City = Towns.Buildings(Town);
  City.Queue.push_back({1, {Stake{entt::null, 0, 10}}, 0});
  CHECK_FALSE(Investing(1));
  // a private funder's is, and only for the building it builds
  City.Queue.clear();
  City.Queue.push_back({1, {Stake{Town, 0, 10}}, 0});
  CHECK(Investing(1));
  CHECK_FALSE(Investing(2));
  // as is one the state joins them in paying for
  City.Queue.front().Funders.push_back(Stake{entt::null, 0, 10});
  CHECK(Investing(1));
  City.Queue.clear();
  CHECK_FALSE(Investing(1));
}

// -------------------------------------------------------------- window

TEST_CASE("City management tab - a BUILDINGS button sits under PROJECTS, "
          "inside the actions box, and shows with the tab") {
  BuildingsWorld World;
  CHECK_FALSE(World.Find("city_tab_buildings").Visible);

  World.Tab.ShowFor(std::string("Sargot"));
  const UiElement Actions = World.Find("city_tab_actions");
  const UiElement Projects = World.Find("city_tab_projects");
  const UiElement Market = World.Find("city_tab_market");
  const UiElement Buildings = World.Find("city_tab_buildings");
  CHECK(Buildings.Visible);
  CHECK(Buildings.Left == doctest::Approx(Projects.Left));
  CHECK_GE(Buildings.Top, Projects.Top + Projects.Height);
  CHECK_GE(Buildings.Top, Market.Top + Market.Height);
  CHECK_GT(Projects.Top, Actions.Top);
  CHECK_LT(Buildings.Top + Buildings.Height, Actions.Top + Actions.Height);
  REQUIRE_FALSE(Buildings.Children.empty());
  CHECK_EQ(Overlays().GetModel().Find(Buildings.Children[0])->Caption,
           "BUILDINGS");

  World.Tab.ShowFor(std::nullopt);
  CHECK_FALSE(World.Find("city_tab_buildings").Visible);
}

TEST_CASE("City management tab - BUILDINGS opens a window titled Buildings "
          "in the middle of the screen, a ruled table of each building "
          "built, and its X closes it") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  CityBuildingsEvent Sent = Report(20);
  BuildingReport Unbuilt{"Mill", 0, 0, 0, "mill", 0, 100, 60};
  Sent.Buildings.insert(Sent.Buildings.begin() + 1, Unbuilt);
  Sent.Buildings[0].Profit = 30;
  Sent.Buildings[0].StateShare = 75;
  World.Tab.ShowBuildings(Sent);
  CHECK_FALSE(World.Tab.BuildingsOpen());
  CHECK_FALSE(World.Find("city_buildings_window").Visible);
  CHECK_FALSE(World.Find("city_buildings_0_label").Visible);

  World.Press("city_tab_buildings");
  CHECK(World.Tab.BuildingsOpen());
  const UiElement Window = World.Find("city_buildings_window");
  const UiElement Box = World.Find("city_buildings_box");
  CHECK(Window.Visible);
  CHECK(Window.Left + Window.Width * 0.5f ==
        doctest::Approx(kWindowsCentreX));
  CHECK(Window.Top + Window.Height * 0.5f == doctest::Approx(0.5f));
  CHECK_EQ(World.Find("city_buildings_window_title").Caption, "Buildings");
  CHECK(Box.Visible);
  CHECK_LT(World.Find("city_buildings_close").Top +
               World.Find("city_buildings_close").Height,
           Box.Top);

  // the headings, left to right, over a band
  float Right = 0.f;
  for (const auto& [Key, Heading] :
       std::vector<std::pair<std::string, std::string>>{
           {"label", "Building"},
           {"level", "Level"},
           {"employment", "Employment"},
           {"profit", "Cashflow"}}) {
    const UiElement Cell = World.Find("city_buildings_heading_" + Key);
    CHECK_EQ(Cell.Caption, Heading);
    CHECK_EQ(Cell.Parent, Box.Name);
    CHECK_GE(Cell.Left, Right);
    Right = Cell.Left + Cell.Width;
  }
  CHECK(World.Find("city_buildings_rules_heading_band").Visible);
  CHECK(World.Find("city_buildings_rules_column_4").Visible);
  CHECK(Overlays().GetModel().Find("city_buildings_heading_ownership_" +
                                   std::to_string(World.Thread)) == nullptr);

  // a line for each building, those built first and the mill after them
  const std::vector<std::vector<std::string>> Expected = {
      {"Guard post", "2", "10 / 10", "+30/min"},
      {"Hunting lodge", "3", "12 / 15", "0/min"},
      {"Mine", "10", "0 / 50", "0/min"},
      {"Mill", "0", "n/a", "n/a"}};
  const std::array<std::string, 4> Keys{"label", "level", "employment",
                                        "profit"};
  for (std::size_t i = 0; i < Expected.size(); ++i) {
    for (std::size_t c = 0; c < Keys.size(); ++c) {
      const UiElement Cell = World.Find("city_buildings_" + std::to_string(i) +
                                        "_" + Keys[c]);
      CHECK(Cell.Visible);
      CHECK_EQ(Cell.Caption, Expected[i][c]);
      CHECK_LE(Cell.Top + Cell.Height, Box.Height);
      CHECK_GT(Cell.Top, World.Find("city_buildings_heading_label").Top);
    }
    // and its MANAGE button at the box's right, beside it
    // the mill has a FUND button there instead
    const bool Built = i < 3;
    const UiElement Manage =
        World.Find("city_buildings_manage_" + std::to_string(i));
    const UiElement Fund =
        World.Find("city_buildings_fund_" + std::to_string(i));
    CHECK_EQ(Manage.Visible, Built);
    CHECK_EQ(Fund.Visible, !Built);
    const UiElement& Button = Built ? Manage : Fund;
    CHECK_EQ(Overlays().GetModel().Find(Button.Children[0])->Caption,
             Built ? "MANAGE" : "FUND (60)");
    CHECK_LE(Button.Left + Button.Width, Box.Left + Box.Width);
    CHECK_GE(Button.Left, Box.Left + Right);
  }
  CHECK(Overlays().GetModel().Find("city_buildings_4_label_" +
                                   std::to_string(World.Thread)) == nullptr);

  World.Press("city_buildings_close");
  CHECK_FALSE(World.Tab.BuildingsOpen());
  CHECK_FALSE(World.Find("city_buildings_window").Visible);
  CHECK_FALSE(World.Find("city_buildings_0_label").Visible);
  CHECK_FALSE(World.Find("city_buildings_manage_0").Visible);
  CHECK_FALSE(World.Find("city_buildings_rules_heading_band").Visible);
  CHECK(World.Tab.IsOpen());
}

TEST_CASE("City management tab - an unbuilt building's FUND button has the "
          "state pay for its first level, and is left off while investors "
          "build it or it can't be funded") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  BuildingReport Mill{"Mill", 0, 0, 0, "mill", 0, 100, 60};
  BuildingReport Farm{"Farm", 1, 4, 4, "farm", 12, 100, 0};
  BuildingReport Quarry{"Quarry", 0, 0, 0, "quarry", 0, 100, 80};
  BuildingReport Kiln{"Kiln", 0, 0, 0, "kiln", 0, 100, 0};
  // the built building is put first, however it was sent
  World.Tab.ShowBuildings(
      CityBuildingsEvent({Mill, Quarry, Farm, Kiln}, ClassCounts{}, 0));
  World.Press("city_tab_buildings");
  CHECK_EQ(World.Find("city_buildings_0_label").Caption, "Farm");
  CHECK_EQ(World.Find("city_buildings_1_label").Caption, "Mill");
  CHECK_EQ(World.Find("city_buildings_2_label").Caption, "Quarry");
  CHECK_EQ(World.Find("city_buildings_3_label").Caption, "Kiln");
  CHECK(World.Find("city_buildings_manage_0").Visible);
  CHECK_FALSE(World.Find("city_buildings_fund_0").Visible);
  CHECK_FALSE(World.Find("city_buildings_manage_1").Visible);
  CHECK(World.Find("city_buildings_fund_1").Visible);
  CHECK(World.Find("city_buildings_fund_2").Visible);
  // nothing to pay for, so no button
  CHECK_FALSE(World.Find("city_buildings_manage_3").Visible);
  CHECK_FALSE(World.Find("city_buildings_fund_3").Visible);

  World.Press("city_buildings_fund_2");
  CHECK_EQ(World.Funded, std::vector<std::string>{"quarry"});
  // a hidden button isn't pressable, and a built building's line has none
  World.Press("city_buildings_fund_0");
  World.Press("city_buildings_fund_3");
  CHECK_EQ(World.Funded.size(), 1u);

  // investors building the mill take its button away, and it returns
  Mill.Investing = true;
  World.Tab.ShowBuildings(
      CityBuildingsEvent({Mill, Quarry, Farm, Kiln}, ClassCounts{}, 0));
  CHECK_FALSE(World.Find("city_buildings_fund_1").Visible);
  CHECK(World.Find("city_buildings_fund_2").Visible);
  World.Press("city_buildings_fund_1");
  CHECK_EQ(World.Funded.size(), 1u);
  Mill.Investing = false;
  World.Tab.ShowBuildings(
      CityBuildingsEvent({Mill, Quarry, Farm, Kiln}, ClassCounts{}, 0));
  CHECK(World.Find("city_buildings_fund_1").Visible);

  // once built, its line is managed instead, and the cost shown follows
  Mill.Level = 1;
  Mill.Places = 4;
  World.Tab.ShowBuildings(
      CityBuildingsEvent({Mill, Quarry, Farm, Kiln}, ClassCounts{}, 0));
  // each group stays in the order it was sent
  CHECK_EQ(World.Find("city_buildings_0_label").Caption, "Mill");
  CHECK_EQ(World.Find("city_buildings_0_employment").Caption, "0 / 4");
  CHECK_EQ(World.Find("city_buildings_1_label").Caption, "Farm");
  CHECK(World.Find("city_buildings_manage_0").Visible);
  CHECK(World.Find("city_buildings_manage_1").Visible);
  CHECK_FALSE(World.Find("city_buildings_fund_0").Visible);
  CHECK_FALSE(World.Find("city_buildings_fund_1").Visible);
  Quarry.Cost = 90;
  World.Tab.ShowBuildings(
      CityBuildingsEvent({Mill, Quarry, Farm, Kiln}, ClassCounts{}, 0));
  const UiElement Fund = World.Find("city_buildings_fund_2");
  CHECK_EQ(Overlays().GetModel().Find(Fund.Children[0])->Caption,
           "FUND (90)");
}

TEST_CASE("City management tab - a building's profit is green while it "
          "gains, red at a loss, and plain at none") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  BuildingReport Farm{"Farm", 1, 4, 4, "farm", 12, 75, 100, 0, 30};
  BuildingReport Mine{"Mine", 2, 8, 3, "mine", -5, 100, 0, 40, 5};
  BuildingReport Post{"Guard post", 1, 4, 4, "post", 0, 100, 0, 0, 0};
  World.Tab.ShowBuildings(
      CityBuildingsEvent({Farm, Mine, Post}, ClassCounts{}, 0));
  World.Press("city_tab_buildings");
  CHECK_EQ(World.Find("city_buildings_0_profit").Caption, "+12/min");
  CHECK_EQ(World.Find("city_buildings_0_profit").TextColour, "#6FCF6F");
  CHECK_EQ(World.Find("city_buildings_1_profit").Caption, "-5/min");
  CHECK_EQ(World.Find("city_buildings_1_profit").TextColour, "#E06060");
  CHECK_EQ(World.Find("city_buildings_2_profit").TextColour, "");
  // and changes with it
  Farm.Profit = 0;
  World.Tab.ShowBuildings(
      CityBuildingsEvent({Farm, Mine, Post}, ClassCounts{}, 0));
  CHECK_EQ(World.Find("city_buildings_0_profit").TextColour, "");
  // the other figures stay in the style's colour
  CHECK_EQ(World.Find("city_buildings_1_label").TextColour, "");
}

TEST_CASE("City management tab - MANAGE opens a window over the buildings "
          "window with its building's figures, and buttons funding a level "
          "and buying out its owners while they can be") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  BuildingReport Farm{"Farm", 1, 4, 4, "farm", 12, 75, 100, 0, 30};
  Farm.Owners = {{"State", 75}, {"Nobles of Sargot", 25}};
  BuildingReport Mine{"Mine", 2, 8, 3, "mine", -3, 100, 0, 40, 5};
  World.Tab.ShowBuildings(CityBuildingsEvent({Farm, Mine}, ClassCounts{}, 0));
  World.Press("city_tab_buildings");
  CHECK_FALSE(World.Tab.ManageOpen());
  CHECK_FALSE(World.Find("city_building_manage").Visible);

  World.Press("city_buildings_manage_0");
  REQUIRE(World.Tab.ManageOpen());
  const UiElement Manage = World.Find("city_building_manage");
  CHECK(Manage.Visible);
  CHECK_EQ(World.Find("city_building_manage_title").Caption, "Farm");
  CHECK_EQ(World.Find("city_building_manage_level").Caption, "1");
  CHECK_EQ(World.Find("city_building_manage_employment").Caption, "4 / 4");
  // revenue is never a loss, so it carries no sign; profit does, in colour
  CHECK_EQ(World.Find("city_building_manage_revenue").Caption, "30/min");
  CHECK_EQ(World.Find("city_building_manage_profit").Caption, "+12/min");
  CHECK_EQ(World.Find("city_building_manage_profit").TextColour, "#6FCF6F");
  CHECK_EQ(World.Find("city_building_manage_ownership_title").Caption,
           "Ownership");
  CHECK_EQ(World.Find("city_building_manage_costs_title").Caption,
           "Costs");
  CHECK(Overlays().GetModel().Find("city_building_manage_ownership_" +
                                   std::to_string(World.Thread)) == nullptr);

  // who owns it, as a pie in the window's box, round in its viewport
  const UiElement Pie = World.Find("city_building_manage_ownership_pie");
  const UiElement ManageBox = World.Find("city_building_manage_box");
  CHECK(Pie.Visible);
  CHECK_GE(Pie.Left, ManageBox.Left);
  CHECK_LE(Pie.Left + Pie.Width, ManageBox.Left + ManageBox.Width);
  CHECK_GE(Pie.Top, ManageBox.Top);
  CHECK_LE(Pie.Top + Pie.Height, ManageBox.Top + ManageBox.Height);
  CHECK_GE(Pie.Layer, ManageBox.Layer);
  std::set<std::string> Colours;
  for (const std::string& Strip : Pie.Children) {
    const UiElement* Drawn = Overlays().GetModel().Find(Strip);
    if (Drawn->Visible) Colours.insert(Drawn->Material);
  }
  CHECK(Colours == std::set<std::string>{UiStyle::Game().ChartColour(0),
                                         UiStyle::Game().ChartColour(1)});
  // a cursor over a slice names its holder beside it, and nothing off it
  const std::string Tooltip =
      PlayerOverlayName(World.Thread) + "_tooltip";
  const auto Point = [&World, &Pie, &Tooltip](float AcrossX, float DownY) {
    Overlays().OverlayCursorCheck(CursorMovementEvent(
        {0.f, 0.f},
        {Pie.Left + Pie.Width * (0.5f + 0.5f * AcrossX),
         Pie.Top + Pie.Height * (0.5f + 0.5f * DownY)},
        World.Thread, nullptr));
    const UiElement* Shown = Overlays().GetModel().Find(Tooltip);
    return Shown != nullptr && Shown->Visible
               ? Overlays().GetModel().Find(Tooltip + "_text")->Caption
               : std::string();
  };
  CHECK_EQ(Point(0.8f, 0.f), "State (75%)");
  CHECK_EQ(Point(-0.5f, -0.5f), "Nobles of Sargot (25%)");
  CHECK_GT(Overlays().GetModel().Find(Tooltip)->Layer, Manage.Layer);
  CHECK_EQ(Point(0.f, 0.f), "State (75%)");
  CHECK_EQ(Point(0.9f, -0.9f), "");
  CHECK_EQ(Point(-0.5f, -0.5f), "Nobles of Sargot (25%)");
  // drawn over the buildings window, which is drawn over the tab
  const UiElement Window = World.Find("city_buildings_window");
  CHECK_GT(Manage.Layer, World.Find("city_buildings_box").Layer);
  CHECK_GT(Window.Layer, World.Find("city_tab_actions").Layer);
  CHECK_GT(World.Find("city_buildings_manage_0").Layer,
           World.Find("city_tab_market").Layer);

  const UiElement Fund = World.Find("city_building_manage_fund");
  CHECK(Fund.Visible);
  CHECK_EQ(Overlays().GetModel().Find(Fund.Children[0])->Caption,
           "FUND LEVEL (100)");
  CHECK_FALSE(World.Find("city_building_manage_buy").Visible);
  World.Press("city_building_manage_fund");
  CHECK_EQ(World.Funded, std::vector<std::string>{"farm"});

  // another line's MANAGE moves it on to that building
  World.Press("city_buildings_manage_1");
  CHECK_EQ(World.Find("city_building_manage_title").Caption, "Mine");
  CHECK_FALSE(World.Find("city_building_manage_fund").Visible);
  const UiElement Buy = World.Find("city_building_manage_buy");
  CHECK(Buy.Visible);
  CHECK_EQ(Overlays().GetModel().Find(Buy.Children[0])->Caption,
           "BUY OUT (40)");
  World.Press("city_building_manage_buy");
  CHECK_EQ(World.Bought, std::vector<std::string>{"mine"});

  // kept up to date, and closed once its building is gone
  Mine.Profit = 9;
  World.Tab.ShowBuildings(CityBuildingsEvent({Farm, Mine}, ClassCounts{}, 0));
  CHECK_EQ(World.Find("city_building_manage_profit").Caption, "+9/min");
  World.Tab.ShowBuildings(CityBuildingsEvent({Farm}, ClassCounts{}, 0));
  CHECK_FALSE(World.Tab.ManageOpen());
  CHECK_FALSE(World.Find("city_building_manage_buy").Visible);

  // its X closes it alone, and the buildings window closes it too
  World.Press("city_buildings_manage_0");
  World.Press("city_building_manage_close");
  CHECK_FALSE(World.Tab.ManageOpen());
  CHECK(World.Tab.BuildingsOpen());
  // its pie's label goes with it
  CHECK_FALSE(Overlays()
                  .GetModel()
                  .Find(PlayerOverlayName(World.Thread) +
                        "_tooltip")
                  ->Visible);
  World.Press("city_buildings_manage_0");
  World.Press("city_buildings_close");
  CHECK_FALSE(World.Tab.ManageOpen());
  CHECK_FALSE(World.Find("city_building_manage").Visible);
  CHECK_FALSE(World.Find("city_building_manage_fund").Visible);
  // a press already on its way when it closed does nothing
  World.Inbox.Enqueue(CityBuildingFundPressedCommand{});
  World.Inbox.Enqueue(CityBuildingBuyPressedCommand{});
  World.Inbox.Enqueue(CityBuildingManagePressedCommand{0});
  World.Inbox.Dispatch();
  CHECK_EQ(World.Funded.size(), 1u);
  CHECK_EQ(World.Bought.size(), 1u);
  CHECK_FALSE(World.Tab.ManageOpen());
}

namespace {
// a held press at X, Y, then at each step on from it, then let go there
void DragFrom(int Thread, float X, float Y,
              const std::vector<std::pair<float, float>>& Steps) {
  OverlayController& Control = Overlays();
  Control.OverlayPressedCheck(PressActionCommand(
      ActionContext(X, Y, true, Thread, nullptr), false));
  for (const auto& [DX, DY] : Steps) {
    X += DX;
    Y += DY;
    Control.OverlayPressedCheck(PressActionCommand(
        ActionContext(X, Y, true, Thread, nullptr), false));
  }
  Control.OverlayPressedCheck(PressActionCommand(
      ActionContext(X, Y, false, Thread, nullptr), true));
  Overlays();
}
}  // namespace

TEST_CASE("City management tab - a window is dragged by its margin, with "
          "all it holds, and kept inside the viewport") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  BuildingReport Farm{"Farm", 1, 4, 4, "farm", 12, 75, 100};
  World.Tab.ShowBuildings(CityBuildingsEvent({Farm}, ClassCounts{}, 0));
  World.Press("city_tab_buildings");
  const UiElement Window = World.Find("city_buildings_window");
  const UiElement Box = World.Find("city_buildings_box");
  const UiElement Close = World.Find("city_buildings_close");
  const UiElement Manage = World.Find("city_buildings_manage_0");
  const UiElement Bar = World.Find("city_buildings_scroll");

  SUBCASE("a press on the margin, in steps, moves it all as far") {
    DragFrom(World.Thread, 0.5f, Window.Top + Window.Height - 0.004f,
             {{-0.05f, 0.02f}, {-0.05f, 0.f}});
    CHECK(World.Find("city_buildings_window").Left ==
          doctest::Approx(Window.Left - 0.1f));
    CHECK(World.Find("city_buildings_window").Top ==
          doctest::Approx(Window.Top + 0.02f));
    for (const UiElement* Was : {&Box, &Close, &Manage, &Bar}) {
      const std::string Name = Was->Name.substr(0, Was->Name.rfind('_'));
      CHECK(World.Find(Name).Left == doctest::Approx(Was->Left - 0.1f));
      CHECK(World.Find(Name).Top == doctest::Approx(Was->Top + 0.02f));
    }
    // a line inside the box moves with it
    CHECK(World.Find("city_buildings_0_label").Parent == Box.Name);

    // let go, a press that moves does nothing more
    DragFrom(World.Thread, 0.99f, 0.99f, {{-0.2f, 0.f}});
    CHECK(World.Find("city_buildings_window").Left ==
          doctest::Approx(Window.Left - 0.1f));

    // a button made after the move is where its window is
    BuildingReport Mine{"Mine", 2, 8, 3, "mine", -3, 100, 80};
    World.Tab.ShowBuildings(
        CityBuildingsEvent({Farm, Mine}, ClassCounts{}, 0));
    const UiElement Second = World.Find("city_buildings_manage_1");
    CHECK(Second.Left + Second.Width ==
          doctest::Approx(Manage.Left + Manage.Width - 0.1f));
    CHECK_GT(Second.Top, World.Find("city_buildings_manage_0").Top);
    World.Press("city_buildings_manage_1");
    World.Press("city_building_manage_fund");
    CHECK_EQ(World.Funded, std::vector<std::string>{"mine"});
  }

  SUBCASE("it stops at the viewport's edges, holding the same point") {
    DragFrom(World.Thread, 0.5f, Window.Top + Window.Height - 0.004f,
             {{-0.5f, -0.5f}, {0.05f, 0.f}});
    // the cursor went past the edge, and back, still short of its hold
    CHECK(World.Find("city_buildings_window").Left == doctest::Approx(0.f));
    CHECK(World.Find("city_buildings_window").Top == doctest::Approx(0.f));
    CHECK(World.Find("city_buildings_box").Top ==
          doctest::Approx(Box.Top - Window.Top));
  }

  SUBCASE("a press on what it holds, or past it, doesn't move it") {
    DragFrom(World.Thread, Box.Left + 0.1f, Box.Top + 0.1f, {{0.1f, 0.1f}});
    DragFrom(World.Thread, Bar.Left + Bar.Width * 0.5f, Bar.Top + 0.01f,
             {{0.1f, 0.1f}});
    DragFrom(World.Thread, 0.5f, Window.Top + Window.Height + 0.01f,
             {{0.1f, 0.1f}});
    CHECK(World.Find("city_buildings_window").Left ==
          doctest::Approx(Window.Left));
    CHECK(World.Find("city_buildings_window").Top ==
          doctest::Approx(Window.Top));
    // and its X still closes it
    World.Press("city_buildings_close");
    CHECK_FALSE(World.Tab.BuildingsOpen());
  }

  SUBCASE("the window drawn over it is dragged, not it") {
    World.Press("city_buildings_manage_0");
    const UiElement Over = World.Find("city_building_manage");
    DragFrom(World.Thread, Over.Left + Over.Width * 0.5f,
             Over.Top + Over.Height - 0.003f, {{0.05f, 0.05f}});
    CHECK(World.Find("city_building_manage").Left ==
          doctest::Approx(Over.Left + 0.05f));
    CHECK(World.Find("city_buildings_window").Left ==
          doctest::Approx(Window.Left));
  }

  SUBCASE("a closed window isn't dragged") {
    World.Press("city_buildings_close");
    DragFrom(World.Thread, 0.5f, Window.Top + Window.Height - 0.004f,
             {{0.1f, 0.1f}});
    CHECK(World.Find("city_buildings_window").Left ==
          doctest::Approx(Window.Left));
  }
}

TEST_CASE("City management tab - the windows it opens stand clear of it, "
          "and a window dragged over it takes the presses there, so what "
          "it is drawn over isn't pressed through it") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Press("city_tab_buildings");
  const UiElement Window = World.Find("city_buildings_window");
  const UiElement Panel = World.Find("city_tab_panel");
  CHECK_GT(Window.Left, Panel.Left + Panel.Width);
  const UiElement Market = World.Find("city_tab_market");
  DragFrom(World.Thread, Window.Left + Window.Width * 0.5f,
           Window.Top + Window.Height - 0.004f,
           {{Market.Left - Window.Left, 0.f}});
  REQUIRE(World.Find("city_buildings_window").Left ==
          doctest::Approx(Market.Left));
  World.Press("city_tab_market");
  CHECK(World.Tab.BuildingsOpen());
  CHECK_FALSE(World.Tab.MarketOpen());
  // once it is closed nothing is in the way
  World.Press("city_buildings_close");
  World.Press("city_tab_market");
  CHECK(World.Tab.MarketOpen());
}

TEST_CASE("City management tab - the buildings window keeps up while "
          "closed, and lines for buildings a city no longer has are "
          "hidden") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Tab.ShowBuildings(Report(20));
  World.Press("city_tab_buildings");
  World.Tab.ShowBuildings(
      CityBuildingsEvent({{"Guard post", 2, 10, 4}}, ClassCounts{}, 8));
  CHECK_EQ(World.Find("city_buildings_0_employment").Caption, "4 / 10");
  CHECK(World.Find("city_buildings_0_label").Visible);
  CHECK_FALSE(World.Find("city_buildings_1_label").Visible);
  CHECK_FALSE(World.Find("city_buildings_2_employment").Visible);
  CHECK_FALSE(World.Find("city_buildings_manage_1").Visible);

  World.Press("city_buildings_close");
  World.Tab.ShowBuildings(Report(1));
  CHECK_EQ(World.Find("city_buildings_2_label").Caption, "Mine");
  CHECK_FALSE(World.Find("city_buildings_2_label").Visible);
  World.Press("city_tab_buildings");
  CHECK(World.Find("city_buildings_2_label").Visible);
  CHECK(World.Find("city_buildings_manage_2").Visible);
}

TEST_CASE("City management tab - security is under the total in the city's "
          "population box, kept up to date") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  const UiElement Security = World.Find("city_tab_population_security");
  const UiElement Label = World.Find("city_tab_population_security_label");
  const UiElement Total = World.Find("city_tab_population_total");
  const UiElement Box = World.Find("city_tab_population");
  CHECK(Security.Visible);
  CHECK_EQ(Label.Caption, "Security");
  CHECK_EQ(Security.Parent, Box.Name);
  CHECK_GT(Security.Top, Total.Top);
  CHECK_LE(Security.Top + Security.Height, Box.Height);
  CHECK_LT(Box.Top + Box.Height, World.Find("city_tab_actions").Top);
  World.Tab.ShowBuildings(Report(20));
  CHECK_EQ(World.Find("city_tab_population_security").Caption, "20");
  World.Tab.ShowBuildings(Report(6));
  CHECK_EQ(World.Find("city_tab_population_security").Caption, "6");
}

TEST_CASE("City management tab - the buildings, market and projects windows "
          "are never open together, and close with the tab") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Press("city_tab_buildings");
  REQUIRE(World.Tab.BuildingsOpen());
  World.Press("city_tab_market");
  CHECK(World.Tab.MarketOpen());
  CHECK_FALSE(World.Tab.BuildingsOpen());
  World.Press("city_tab_buildings");
  CHECK(World.Tab.BuildingsOpen());
  CHECK_FALSE(World.Tab.MarketOpen());
  World.Press("city_tab_projects");
  CHECK(World.Tab.ProjectsOpen());
  CHECK_FALSE(World.Tab.BuildingsOpen());
  CHECK_FALSE(World.Find("city_buildings_box").Visible);

  World.Press("city_tab_buildings");
  World.Tab.ShowFor(std::nullopt);
  CHECK_FALSE(World.Tab.BuildingsOpen());
  CHECK_FALSE(World.Find("city_buildings_window").Visible);
  // a press already on its way when the tab closed opens nothing
  World.Inbox.Enqueue(OpenCityBuildingsCommand{});
  World.Inbox.Dispatch();
  CHECK_FALSE(World.Tab.BuildingsOpen());
}

TEST_CASE("City management tab - its action buttons make a grid: two "
          "columns kept in line at their outer edges, a row each, and the "
          "last across both") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  const UiElement Projects = World.Find("city_tab_projects");
  const UiElement Market = World.Find("city_tab_market");
  const UiElement Buildings = World.Find("city_tab_buildings");
  const UiElement People = World.Find("city_tab_classes");
  const UiElement Construction = World.Find("city_tab_construction");
  const UiElement Actions = World.Find("city_tab_actions");
  // a caption too wide for its column grows inwards, so widths are the
  // font's to settle, and only the outer edges are held
  for (const UiElement* Each : {&Projects, &Market, &Buildings, &People}) {
    CHECK_GE(Each->Left, Actions.Left);
    CHECK_LE(Each->Left + Each->Width, Actions.Left + Actions.Width);
  }
  CHECK(Buildings.Left == doctest::Approx(Projects.Left));
  CHECK_LT(Projects.Left + Projects.Width, Market.Left);
  CHECK_LT(Buildings.Left + Buildings.Width, People.Left);
  CHECK(Market.Top == doctest::Approx(Projects.Top));
  CHECK(People.Top == doctest::Approx(Buildings.Top));
  CHECK_GT(Buildings.Top, Projects.Top);
  // the same room each side of the columns, and the same gap between rows
  CHECK(Projects.Left - Actions.Left ==
        doctest::Approx(Actions.Left + Actions.Width - Market.Left -
                        Market.Width));
  CHECK(People.Left + People.Width ==
        doctest::Approx(Market.Left + Market.Width));
  CHECK(Construction.Top - Buildings.Top ==
        doctest::Approx(Buildings.Top - Projects.Top));
  CHECK(Construction.Left == doctest::Approx(Projects.Left));
  CHECK(Construction.Left + Construction.Width ==
        doctest::Approx(Market.Left + Market.Width));
}

// ------------------------------------------------------ population window

TEST_CASE("City management tab - POPULATION opens a window in the middle "
          "of the screen with a line for each class: its heads, living, "
          "income and savings, and its X closes it") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  ClassCounts Heads{};
  Heads[kPeasants] = 40;
  CityPopulationEvent People(Heads);
  People.Living[kPeasants] = 14000;
  People.Income[kPeasants] = 135;
  People.Savings[kPeasants] = 12;
  People.Income[static_cast<std::size_t>(SocialClass::Noble)] = -5;
  World.Tab.ShowClasses(People);
  CHECK_FALSE(World.Find("city_population_window").Visible);
  CHECK_FALSE(World.Find("city_population_1_heads").Visible);

  // under MARKET, in its column
  const UiElement Button = World.Find("city_tab_classes");
  const UiElement Market = World.Find("city_tab_market");
  CHECK(Button.Visible);
  CHECK_GT(Button.Top, Market.Top);
  CHECK(Button.Left + Button.Width ==
        doctest::Approx(Market.Left + Market.Width));

  World.Press("city_tab_classes");
  CHECK(World.Tab.PopulationOpen());
  const UiElement Window = World.Find("city_population_window");
  CHECK(Window.Visible);
  CHECK(Window.Left + Window.Width * 0.5f ==
        doctest::Approx(kWindowsCentreX));
  CHECK(Window.Top + Window.Height * 0.5f == doctest::Approx(0.5f));
  const UiElement Box = World.Find("city_population_box");
  CHECK(Box.Bordered);
  CHECK_EQ(World.Find("city_population_0_living").Caption, "LIVING");
  CHECK_EQ(World.Find("city_population_1_label").Caption, "Peasants");
  CHECK_EQ(World.Find("city_population_1_heads").Caption, "40");
  // a whole stratum is 100
  CHECK_EQ(World.Find("city_population_1_living").Caption, "140");
  CHECK_EQ(World.Find("city_population_1_income").Caption, "1.35");
  CHECK_EQ(World.Find("city_population_1_savings").Caption, "12");
  CHECK_EQ(World.Find("city_population_3_income").Caption, "-0.05");
  const UiElement Last = World.Find("city_population_5_met");
  CHECK(Last.Visible);
  CHECK_LE(Last.Top + Last.Height, Box.Height);
  CHECK_LE(Last.Left + Last.Width, Box.Width);
  // the columns don't overlap
  CHECK_LE(World.Find("city_population_1_label").Left +
               World.Find("city_population_1_label").Width,
           World.Find("city_population_1_heads").Left);
  // a whole number of hundredths is written whole
  People.Income[kPeasants] = 200;
  World.Tab.ShowClasses(People);
  CHECK_EQ(World.Find("city_population_1_income").Caption, "2");
  CHECK_EQ(World.Find("city_population_2_income").Caption, "0");

  // titled, and a table: a band behind the headings, a rule between each
  // column, and one under each line
  CHECK_EQ(World.Find("city_population_window_title").Caption, "Population");
  const UiElement Band = World.Find("city_population_rules_heading_band");
  const UiElement Heading = World.Find("city_population_0_heads");
  CHECK_EQ(Band.Parent, Box.Name);
  CHECK_GE(Band.Top + Band.Height, Heading.Top + Heading.Height);
  for (int c = 1; c < 5; ++c) {
    CHECK(World.Find("city_population_rules_column_" + std::to_string(c))
              .Visible);
  }
  const UiElement Rule = World.Find("city_population_rules_column_1");
  CHECK_LE(World.Find("city_population_1_label").Left +
               World.Find("city_population_1_label").Width,
           Rule.Left);
  CHECK_LE(Rule.Left, Heading.Left);
  CHECK_GE(Rule.Top + Rule.Height, Last.Top + Last.Height);
  for (int r = 0; r < 5; ++r) {
    const UiElement Under =
        World.Find("city_population_rules_row_" + std::to_string(r));
    const UiElement Above = World.Find("city_population_" +
                                       std::to_string(r) + "_label");
    const UiElement Below = World.Find("city_population_" +
                                       std::to_string(r + 1) + "_label");
    CHECK_GE(Under.Top, Above.Top + Above.Height);
    CHECK_LE(Under.Top + Under.Height, Below.Top);
  }

  World.Press("city_population_close");
  CHECK_FALSE(World.Tab.PopulationOpen());
  CHECK_FALSE(World.Find("city_population_1_heads").Visible);
  CHECK_FALSE(World.Find("city_population_rules_row_0").Visible);
  CHECK_FALSE(World.Find("city_population_window_title").Visible);
}

TEST_CASE("City management tab - the population window shows the percent of "
          "each class's needs met, rounded down, and a dash for no heads") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  ClassCounts Heads{40, 20, 5, 0, 25};
  ClassCounts Met = AllMet();
  Met[kPeasants] = 7350;
  Met[kPeasants + 1] = kWholeShare - 1;
  Met[static_cast<std::size_t>(SocialClass::Noble)] = -3;
  World.Tab.ShowClasses(CityPopulationEvent(Heads, kNoCapacity, Met));
  CHECK_EQ(World.Find("city_population_0_met").Caption, "NEEDS MET");
  CHECK_EQ(World.Find("city_population_1_met").Caption, "73%");
  // short by a hair is still short
  CHECK_EQ(World.Find("city_population_2_met").Caption, "99%");
  CHECK_EQ(World.Find("city_population_3_met").Caption, "0%");
  CHECK_EQ(World.Find("city_population_4_met").Caption, "-");
  CHECK_EQ(World.Find("city_population_5_met").Caption, "100%");
}

TEST_CASE("City management tab - the population window's pie sits under its "
          "table, and shows with the window") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Tab.ShowClasses(CityPopulationEvent(ClassCounts{40, 20, 5, 0, 35}));
  CHECK_FALSE(World.Find("city_population_pie").Visible);

  World.Press("city_tab_classes");
  const UiElement Pie = World.Find("city_population_pie");
  const UiElement Last = World.Find("city_population_5_met");
  const UiElement Window = World.Find("city_population_window");
  CHECK(Pie.Visible);
  CHECK_GE(Pie.Top, Last.Top + Last.Height);
  CHECK_LE(Pie.Top + Pie.Height, Window.Top + Window.Height);
  CHECK_GE(Pie.Left, Window.Left);
  CHECK_LE(Pie.Left + Pie.Width, Window.Left + Window.Width);
  const std::string Strip = "city_population_pie_" +
                            std::to_string(World.Thread) + "_strip_0";
  CHECK(Overlays().GetModel().Find(Strip)->Visible);

  World.Press("city_population_close");
  CHECK_FALSE(World.Find("city_population_pie").Visible);

  // no one at all draws no pie, rather than failing
  World.Tab.ShowClasses(CityPopulationEvent(ClassCounts{}));
  World.Press("city_tab_classes");
  CHECK_FALSE(Overlays().GetModel().Find(Strip)->Visible);
}

TEST_CASE("City management tab - the population window keeps up while "
          "closed, closes the others, and closes with the tab") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Press("city_tab_buildings");
  World.Press("city_tab_classes");
  CHECK(World.Tab.PopulationOpen());
  CHECK_FALSE(World.Tab.BuildingsOpen());
  World.Press("city_tab_market");
  CHECK_FALSE(World.Tab.PopulationOpen());

  ClassCounts Heads{};
  Heads[static_cast<std::size_t>(SocialClass::Noble)] = 3;
  World.Tab.ShowClasses(CityPopulationEvent(Heads));
  CHECK_EQ(World.Find("city_population_3_heads").Caption, "3");

  World.Press("city_tab_classes");
  World.Tab.ShowFor(std::nullopt);
  CHECK_FALSE(World.Tab.PopulationOpen());
  CHECK_FALSE(World.Find("city_tab_classes").Visible);
  // a press already on its way when the tab closed opens nothing
  World.Inbox.Enqueue(OpenCityPopulationCommand{});
  World.Inbox.Dispatch();
  CHECK_FALSE(World.Tab.PopulationOpen());
}

TEST_CASE("City management tab - the buildings window scrolls its lines "
          "under its headings, and each MANAGE button stays with the "
          "building beside it") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  std::vector<BuildingReport> Many;
  for (int b = 0; b < 30; ++b) {
    Many.push_back({"B" + std::to_string(b), 1, 4, 4, "b" + std::to_string(b),
                    0, 100, 10});
  }
  World.Tab.ShowBuildings(CityBuildingsEvent(Many, ClassCounts{}, 0));
  CHECK_FALSE(World.Tab.Scroll(-1.f));
  World.Press("city_tab_buildings");
  const auto Label = [&World](std::size_t i) {
    return World.Find("city_buildings_" + std::to_string(i) + "_label");
  };
  CHECK_EQ(Label(0).Caption, "B0");
  const UiElement Bar = World.Find("city_buildings_scroll");
  CHECK(Bar.Visible);
  CHECK_LT(Bar.Left + Bar.Width, World.Find("city_buildings_box").Left);
  CHECK_LT(World.Find("city_buildings_scroll_thumb").Height, Bar.Height);

  CHECK(World.Tab.Scroll(-1.f));
  CHECK_GT(World.Find("city_buildings_scroll_thumb").Top, 0.f);
  CHECK_EQ(Label(0).Caption, "B1");
  CHECK_EQ(World.Find("city_buildings_heading_label").Caption, "Building");
  World.Press("city_buildings_manage_0");
  World.Press("city_building_manage_fund");
  CHECK_EQ(World.Funded, std::vector<std::string>{"b1"});
  World.Press("city_building_manage_close");

  World.Tab.Scroll(-1000.f);
  std::size_t Last = 0;
  while (const UiElement* Next = Overlays().GetModel().Find(
             "city_buildings_" + std::to_string(Last + 1) + "_label_" +
             std::to_string(World.Thread))) {
    if (!Next->Visible) break;
    ++Last;
  }
  CHECK_EQ(Label(Last).Caption, "B29");
  CHECK(World.Find("city_buildings_manage_" + std::to_string(Last)).Visible);
  // a press on its way to a line past the last opens nothing
  World.Inbox.Enqueue(CityBuildingManagePressedCommand{Last + 1});
  World.Inbox.Dispatch();
  CHECK_FALSE(World.Tab.ManageOpen());

  const UiElement Thumb = World.Find("city_buildings_scroll_thumb");
  CHECK(Thumb.Top + Thumb.Height == doctest::Approx(Bar.Height));

  World.Tab.Scroll(1000.f);
  CHECK_EQ(Label(0).Caption, "B0");
  CHECK(World.Find("city_buildings_scroll_thumb").Top ==
        doctest::Approx(0.f));
  World.Press("city_buildings_close");
  CHECK_FALSE(World.Find("city_buildings_scroll").Visible);
}

TEST_CASE("Buildings - what a building's turn costs is kept by kind, and "
          "its wages are what its workers are paid") {
  entt::registry Registry;
  const entt::entity Town = City(&Registry, 8, 0, Land(1, 0));
  Registry.get<CityPopulationComponent>(Town).Wages[kPeasants] = 50;
  Work(&Registry, kTicksPerMinute);
  const CityBuildingsComponent& Buildings =
      Registry.get<CityBuildingsComponent>(Town);
  REQUIRE_EQ(Buildings.Spent.size(), Buildings.Buildings.size());
  // 8 lumberjacks at 50 a tick, and no inputs or upkeep
  CHECK_EQ(Buildings.Spent[1].Wages, 400);
  CHECK_EQ(Buildings.Spent[1].Inputs, 0);
  CHECK_EQ(Buildings.Spent[1].Upkeep, 0);
  // what is not worked spends nothing
  CHECK_EQ(Buildings.Spent[2].Wages, 0);
  // and revenue less the costs is the profit
  CHECK_EQ(Buildings.Revenue[1] - Buildings.Spent[1].Wages,
           Buildings.Profit[1]);
}

namespace {
constexpr auto kNoble = static_cast<std::size_t>(SocialClass::Noble);
constexpr auto kWealthy = static_cast<std::size_t>(SocialClass::Wealthy);

// a founded city, each of whose buildings carries the state a StateCoins
// stake, with a player 1 owning it
entt::entity FoundedCity(entt::registry* Registry, int64_t StateCoins) {
  const entt::entity Town = City(Registry, 5, 4, Land(1, 0));
  CityBuildingsComponent& Buildings =
      Registry->get<CityBuildingsComponent>(Town);
  for (std::size_t i = 0; i < Buildings.Buildings.size(); ++i) {
    Buildings.Owners[i] = {{entt::null, 0, StateCoins}};
  }
  Registry->emplace<OwnershipComponent>(Town, 1);
  return Town;
}

// the stake Class holds in the city's i'th building, 0 without one
int64_t StakeOf(const CityBuildingsComponent& Buildings, std::size_t i,
                std::size_t Class) {
  for (const Stake& Each : Buildings.Owners[i]) {
    if (!Each.IsState() && static_cast<std::size_t>(Each.Class) == Class) {
      return Each.Paid;
    }
  }
  return 0;
}

// what the state still holds of the city's i'th building
int64_t StateStakeOf(const CityBuildingsComponent& Buildings, std::size_t i) {
  int64_t Total = 0;
  for (const Stake& Each : Buildings.Owners[i]) {
    if (Each.IsState()) Total += std::max<int64_t>(Each.Paid, 0);
  }
  return Total;
}
}  // namespace

TEST_CASE("Founding stakes - the classes that invest buy every building the "
          "state founded, at what it paid, and the treasury is paid nothing") {
  entt::registry Registry;
  SetStartingMoney(&Registry, 200);
  const entt::entity Town = FoundedCity(&Registry, 100);
  CityPopulationComponent& People =
      Registry.get<CityPopulationComponent>(Town);
  CityBuildingsComponent& Buildings =
      Registry.get<CityBuildingsComponent>(Town);
  // three buildings, 300 of state stakes, bids of 100 and 200 cover them
  People.Invests[kNoble] = 20;
  People.Savings[kNoble] = 100 * kMoneyPerCoin;
  People.Invests[kWealthy] = 20;
  People.Savings[kWealthy] = 200 * kMoneyPerCoin;
  FoundingStakes(&Buildings, &People, Town);
  // each class owns every building, services included, by its bid against
  // the whole bid: 33 and 66 of each 100, with the rounding to the state
  for (std::size_t i = 0; i < Buildings.Buildings.size(); ++i) {
    CHECK_EQ(StakeOf(Buildings, i, kNoble), 33);
    CHECK_EQ(StakeOf(Buildings, i, kWealthy), 66);
    CHECK_EQ(StateStakeOf(Buildings, i), 1);
  }
  // the 297 coins the classes spent are gone, not the treasury's: it is as
  // it was, and their savings fall by what they spent
  CHECK_EQ(MoneyOf(Registry, 1), 200);
  CHECK_EQ(People.Savings[kNoble], 1 * kMoneyPerCoin);
  CHECK_EQ(People.Savings[kWealthy], 2 * kMoneyPerCoin);
}

TEST_CASE("Founding stakes - what the classes' savings can't cover the "
          "state keeps, and nothing to bid buys nothing") {
  entt::registry Registry;
  SetStartingMoney(&Registry, 200);
  const entt::entity Town = FoundedCity(&Registry, 100);
  CityPopulationComponent& People =
      Registry.get<CityPopulationComponent>(Town);
  CityBuildingsComponent& Buildings =
      Registry.get<CityBuildingsComponent>(Town);
  // a bid of 30 covers a tenth of the 300 of state stakes
  People.Invests[kNoble] = 20;
  People.Savings[kNoble] = 30 * kMoneyPerCoin;
  FoundingStakes(&Buildings, &People, Town);
  for (std::size_t i = 0; i < Buildings.Buildings.size(); ++i) {
    CHECK_EQ(StakeOf(Buildings, i, kNoble), 10);
    CHECK_EQ(StateStakeOf(Buildings, i), 90);
  }
  CHECK_EQ(MoneyOf(Registry, 1), 200);
  CHECK_EQ(People.Savings[kNoble], 0);

  // with no savings to bid nothing more is sold and nothing is spent
  FoundingStakes(&Buildings, &People, Town);
  CHECK_EQ(MoneyOf(Registry, 1), 200);
}

TEST_CASE("City management tab - pressing a class's slice of the population "
          "window's Types pie shows where it works, or what it has invested "
          "in") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  CityPopulationEvent People(ClassCounts{40, 20, 5, 0, 35});
  People.Invests[static_cast<std::size_t>(SocialClass::Noble)] = 20;
  People.Spread[0] = {{"Farm", 30}, {"Mill", 10}};
  People.Spread[static_cast<std::size_t>(SocialClass::Noble)] = {{"Bar", 300}};
  People.Earnings[0] = {{"Farm", 27}, {"Mill", 9}};
  World.Tab.ShowClasses(People);
  World.Press("city_tab_classes");
  CHECK_EQ(World.Find("city_population_types_title").Caption, "Types");
  // nothing is picked, so nothing is shown beside it
  CHECK_EQ(World.Find("city_population_spread_title").Caption, "");
  CHECK_EQ(World.Find("city_population_earnings_title").Caption, "");
  const std::string Strip = "city_population_spread_" +
                            std::to_string(World.Thread) + "_strip_0";
  const std::string EarnedStrip = "city_population_earnings_" +
                                  std::to_string(World.Thread) + "_strip_0";
  const auto StripShown = [](const std::string& Name) {
    const UiElement* Found = Overlays().GetModel().Find(Name);
    return Found != nullptr && Found->Visible;
  };
  CHECK_FALSE(StripShown(Strip));
  CHECK_FALSE(StripShown(EarnedStrip));

  // a point in the types pie, Degrees clockwise from the top, half way out
  const auto PressAt = [&World](float Degrees) {
    const UiElement Pie = World.Find("city_population_pie");
    const float Radians = Degrees * 3.14159265f / 180.f;
    const float X = Pie.Left + Pie.Width * (0.5f + 0.25f * std::sin(Radians));
    const float Y = Pie.Top + Pie.Height * (0.5f - 0.25f * std::cos(Radians));
    OverlayController& Control = Overlays();
    Control.OverlayPressedCheck(PressActionCommand(
        ActionContext(X, Y, true, World.Thread, nullptr), false));
    Control.OverlayPressedCheck(PressActionCommand(
        ActionContext(X, Y, false, World.Thread, nullptr), true));
    World.Inbox.Dispatch();
  };
  PressAt(30.f);
  CHECK_EQ(World.Find("city_population_spread_title").Caption,
           "Peasants employment");
  CHECK_EQ(World.Find("city_population_earnings_title").Caption,
           "Peasants income");
  CHECK(StripShown(Strip));
  CHECK(StripShown(EarnedStrip));
  // the nobles are 60 to 65 percent of the way round, the wealthy having no
  // heads and so no slice
  PressAt(225.f);
  CHECK_EQ(World.Find("city_population_spread_title").Caption,
           "Nobles investments");
  // a class with nothing to show draws no slices
  PressAt(340.f);
  CHECK_EQ(World.Find("city_population_spread_title").Caption,
           "Garrison employment");
  CHECK_FALSE(StripShown(Strip));
  CHECK_FALSE(StripShown(EarnedStrip));

  // closed, it takes the pies and their titles with it
  World.Press("city_population_close");
  CHECK_FALSE(World.Find("city_population_spread").Visible);
  CHECK_FALSE(World.Find("city_population_earnings").Visible);
  CHECK_FALSE(World.Find("city_population_earnings_title").Visible);
  CHECK_FALSE(World.Find("city_population_types_title").Visible);
}

// ------------------------------------------------ the construction window

TEST_CASE("Buildings - the management tab's CONSTRUCTION button opens a "
          "window of what the city is building and who pays, and X closes "
          "it") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  CityBuildingsEvent Sent = Report(1);
  Sent.Construction = {{"Mill", "Nobles of Sargot", 40, false, false},
                       {"Housing", "State", 0, true, false},
                       {"Mill", "Private investors", 0, false, true}};
  World.Tab.ShowBuildings(Sent);
  World.Press("city_tab_buildings");
  REQUIRE(World.Tab.BuildingsOpen());
  CHECK_FALSE(World.Tab.ConstructionOpen());
  // only the tab has the button, and it is there with no window open
  CHECK(Overlays().GetModel().Find("city_buildings_construction_" +
                                   std::to_string(World.Thread)) == nullptr);
  CHECK(World.Find("city_tab_construction").Visible);
  World.Press("city_tab_construction");
  CHECK(World.Tab.ConstructionOpen());
  CHECK_FALSE(World.Tab.BuildingsOpen());
  CHECK(World.Find("city_construction_window").Visible);
  CHECK(World.Find("city_construction_0_what").Visible);
  CHECK(World.Find("city_construction_2_progress").Visible);
  World.Press("city_construction_close");
  CHECK_FALSE(World.Tab.ConstructionOpen());
  CHECK_FALSE(World.Find("city_construction_window").Visible);
  CHECK_FALSE(World.Find("city_construction_0_what").Visible);
}

TEST_CASE("Buildings - the construction window has no lines for a city "
          "building nothing, and loses those that are done") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  CityBuildingsEvent Sent = Report(1);
  World.Tab.ShowBuildings(Sent);
  World.Press("city_tab_construction");
  REQUIRE(World.Tab.ConstructionOpen());
  CHECK(Overlays().GetModel().Find("city_construction_0_what_" +
                                         std::to_string(World.Thread)) ==
        nullptr);
  Sent.Construction = {{"Mill", "State", 10, false, false}};
  World.Tab.ShowBuildings(Sent);
  CHECK(World.Find("city_construction_0_what").Visible);
  Sent.Construction.clear();
  World.Tab.ShowBuildings(Sent);
  CHECK_FALSE(World.Find("city_construction_0_what").Visible);
}

TEST_CASE("Buildings - the construction window scrolls lines past its box, "
          "and numbers them by their place in the line") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  CityBuildingsEvent Sent = Report(1);
  for (int i = 0; i < 40; ++i) {
    Sent.Construction.push_back(
        {"Mill" + std::to_string(i), "State", 0, false, false});
  }
  World.Tab.ShowBuildings(Sent);
  World.Press("city_tab_construction");
  REQUIRE(World.Tab.ConstructionOpen());
  CHECK_EQ(World.Find("city_construction_0_what").Caption, "1. Mill0");
  CHECK_EQ(World.Find("city_construction_0_progress").Caption, "0%");
  CHECK_EQ(World.Find("city_construction_1_progress").Caption, "waiting");
  CHECK(World.Find("city_construction_scroll").Visible);

  CHECK(World.Tab.Scroll(-3.f));
  CHECK_EQ(World.Find("city_construction_0_what").Caption, "4. Mill3");
  CHECK_EQ(World.Find("city_construction_0_progress").Caption, "waiting");
  // it stops at the first and at the last lines
  World.Tab.Scroll(3000.f);
  CHECK_EQ(World.Find("city_construction_0_what").Caption, "1. Mill0");
  World.Tab.Scroll(-3000.f);
  CHECK_NE(World.Find("city_construction_0_what").Caption, "1. Mill0");
  World.Press("city_construction_close");
  CHECK_FALSE(World.Find("city_construction_scroll").Visible);
}

TEST_CASE("Buildings - a building's manage window opens a level to "
          "investors, and not for a building with no room for one") {
  BuildingsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  CityBuildingsEvent Sent = Report(1);
  Sent.Buildings[0].Cost = 100;
  Sent.Buildings[0].Name = "guard";
  World.Tab.ShowBuildings(Sent);
  World.Press("city_tab_buildings");
  World.Press("city_buildings_manage_0");
  REQUIRE(World.Tab.ManageOpen());
  CHECK(World.Find("city_building_manage_open").Visible);
  World.Press("city_building_manage_open");
  REQUIRE_EQ(World.Opened.size(), 1u);
  CHECK_EQ(World.Opened[0], "guard");
  // the second has no cost to fund, so no room
  World.Press("city_building_manage_close");
  World.Press("city_buildings_manage_1");
  REQUIRE(World.Tab.ManageOpen());
  CHECK_FALSE(World.Find("city_building_manage_open").Visible);
}
