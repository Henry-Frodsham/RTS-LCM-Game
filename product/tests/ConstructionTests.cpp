// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <optional>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "DetachedRenderQueue.h"
#include "TestPlayerInbox.h"
#include "TestResources.h"
#include "core/ErrorReporter.h"
#include "net/CommandCodec.h"
#include "sim/CityHousing.h"
#include "sim/CityBuildings.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/ECSHelper.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"

// construction and building levels: projects that take materials from a
// city's stock and add levels to its buildings, land that caps them, the
// market keeping enough to build with, and every good of the game made and
// used by something

namespace {
constexpr auto kUnskilled = static_cast<std::size_t>(SocialClass::Unskilled);
constexpr auto kForest = static_cast<std::size_t>(BiomeType::Forest);

// 2 levels of guard post, then a lumber camp allowing 3 levels a forest
// tile, each level employing one head
BuildingsSpec Camps() {
  BuildingsSpec Spec;
  BuildingSpec Guard;
  Guard.Name = Guard.Label = "guard";
  Guard.Staff[static_cast<std::size_t>(SocialClass::Garrison)] = 1;
  Guard.Levels = 2;
  BuildingSpec Lumberjack;
  Lumberjack.Name = Lumberjack.Label = "lumberjack";
  Lumberjack.Staff[static_cast<std::size_t>(SocialClass::Unskilled)] = 1;
  Lumberjack.Land[kForest] = 300;
  Spec.Buildings = {Guard, Lumberjack};
  return Spec;
}

BiomeCounts Forest(int32_t Tiles = 1) {
  BiomeCounts Land{};
  Land[kForest] = Tiles;
  return Land;
}

// a project taking 4 stone and 2 bones, adding 5 lumber camp levels in a
// second
CityProjectSpec Workshop() {
  CityProjectSpec Spec{"workshop", "WORKSHOP", 1.f, 0, 10};
  Spec.Materials = Rates({{kStone, 4}, {kBones, 2}});
  Spec.Levels = {{"lumberjack", 5}};
  return Spec;
}

// a catalogue with TestGoods and a town with Extra (JSON) after its
// population, or the reason it was refused
std::optional<EntityCatalogue> CatalogueWith(const std::string& Extra,
                                             std::string* Why) {
  return EntityCatalogue::Parse(
      R"({ "destroy_label": "DES", "starting_money": 100, )" +
          TestGoodsJson() + R"(
    "found_without_selection": [ "town" ],
    "blueprints": [ { "name": "town", "label": "TOWN", "archetype": "city",
      "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
      "units_per_minute": 0, "population": { "start": 10,
      "seconds_per_person": 10, "mix": { "unskilled": 100 } } )" +
          Extra + " } ] }",
      Why);
}

// a blueprint's buildings, with Extra (JSON) after its list
std::string TestBuildings(const std::string& Extra = "") {
  return R"(, "buildings": { "rings": 0, )" + Extra + R"("list": [
      { "name": "lumberjack", "label": "lumberjack",
        "staff": { "unskilled": 1 }, "land": { "Forest": 3 } } ] })";
}

// Workshop() as a blueprint's projects, with the buildings it adds to
std::string TestWorkshop() {
  return TestBuildings() + R"(, "projects": [ { "name": "workshop",
      "label": "WORKSHOP", "seconds": 1, "capacity": 0, "cost": 10,
      "materials": { "stone": 4, "bones": 2 },
      "levels": { "lumberjack": 5 } } ])";
}

bool RefusedSaying(const std::string& Extra, const char* Part) {
  std::string Why;
  if (CatalogueWith(Extra, &Why).has_value()) return false;
  const bool Found = Why.find(Part) != std::string::npos;
  if (!Found) MESSAGE(Why);
  return Found;
}

// a simulation founding workshop towns for player 1, with no globe
struct TownWorld {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  TestPlayerInbox Inbox;

  TownWorld() {
    std::string Why;
    const std::optional<EntityCatalogue> Catalogue =
        CatalogueWith(TestWorkshop(), &Why);
    REQUIRE_MESSAGE(Catalogue.has_value(), Why);
    Factory.SetCatalogue(*Catalogue);
    Inbox.RegisterWith(&Factory, 1);
  }

  // founded and on player 1's tab
  entt::entity Found() {
    SpawnBlueprintCommand Town("town", "n", "e", Vec3(0.f, 1.f, 0.f),
                               Vec3::UnitY(), BiomeType::Plains, 1);
    const entt::entity Entity = Factory.SpawnFromBlueprint(Town);
    const bool Placed = Entity != entt::null;
    REQUIRE(Placed);
    NoRenderer.Queue.Dispatch();
    Factory.Apply(SelectAtCursorCommand(
        1, SimRay(Vec3(0.f, 2.f, 0.f), -Vec3::UnitY()), false));
    Inbox.TakeSelectionResults();
    return Entity;
  }

  ResourceCounts& Stock(entt::entity Town) {
    return Registry.get<CityStockComponent>(Town).Stock;
  }
};
}  // namespace

// ----------------------------------------------------------- the levels

TEST_CASE("Construction - a land building's levels are capped by its land, "
          "and it starts at its share of the cap") {
  const BuildingsSpec Spec = Camps();
  CHECK_EQ(MaxLevels(Spec.Buildings[0], Forest()), kNoLevelCap);
  CHECK_EQ(MaxLevels(Spec.Buildings[1], Forest()), 3);
  CHECK_EQ(MaxLevels(Spec.Buildings[1], Forest(5)), 15);
  CHECK_EQ(MaxLevels(Spec.Buildings[1], {}), 0);
  // a half of 15, rounded up
  const CityBuildingsComponent City = StartingBuildings(Spec, Forest(5));
  CHECK_EQ(City.Levels, std::vector<int32_t>{2, 8});
  CHECK_EQ(City.MaxLevels, std::vector<int32_t>{kNoLevelCap, 15});
  CHECK_EQ(City.Places(1), 8);
  CHECK_EQ(City.Places(1, kUnskilled), 8);
  CHECK_EQ(City.Places(1, static_cast<std::size_t>(SocialClass::Skilled)), 0);
  // with no land at all it has none, and starts at none
  CHECK_EQ(StartingBuildings(Spec, {}).Levels, std::vector<int32_t>{2, 0});
}

TEST_CASE("Construction - a land building with levels starts at them, up to "
          "its cap, and every land building can start at all or none") {
  BuildingsSpec Spec = Camps();
  Spec.Buildings[1].Levels = 2;
  Spec.Buildings[1].HasLevels = true;
  CHECK_EQ(StartingBuildings(Spec, Forest(5)).Levels[1], 2);
  Spec.Buildings[1].Levels = 40;
  CHECK_EQ(StartingBuildings(Spec, Forest(5)).Levels[1], 15);
  Spec.Buildings[1].HasLevels = false;
  Spec.LandStart = 100;
  CHECK_EQ(StartingBuildings(Spec, Forest(5)).Levels[1], 15);
  Spec.LandStart = 0;
  CHECK_EQ(StartingBuildings(Spec, Forest(5)).Levels[1], 0);
}

TEST_CASE("Construction - levels are added up to a building's cap, and to "
          "no building a city hasn't") {
  CityBuildingsComponent City = StartingBuildings(Camps(), Forest(2));
  CHECK_EQ(City.Levels[1], 3);
  CHECK_EQ(AddLevels(&City, "lumberjack", 2), 2);
  CHECK_EQ(AddLevels(&City, "lumberjack", 2), 1);
  CHECK_EQ(City.Levels[1], 6);
  CHECK_EQ(AddLevels(&City, "guard", 1000), 1000);
  CHECK_EQ(AddLevels(&City, "guard", -3), 0);
  CHECK_EQ(AddLevels(&City, "baker", 1), 0);
  CHECK_EQ(City.Levels, std::vector<int32_t>{1002, 6});
}

TEST_CASE("Construction - a city's work fills its buildings' places, and "
          "the state hash sees them") {
  entt::registry A;
  entt::registry B;
  for (entt::registry* World : {&A, &B}) {
    const entt::entity Town = World->create();
    World->emplace<TransformComponent>(Town, Vec3::UnitY(), Vec3::UnitY());
    CityPopulationComponent People;
    People.Heads[kUnskilled] = 50;
    World->emplace<CityPopulationComponent>(Town, People);
    World->emplace<CityStockComponent>(Town, StartingStock(TestGoods()));
    World->emplace<CityBuildingsComponent>(
        Town, StartingBuildings(Camps(), Forest(12)));
  }
  WorkBuildings(&A);
  const entt::entity Town = A.view<CityBuildingsComponent>().front();
  // 18 of 36 levels, a head each
  CHECK_EQ(A.get<CityBuildingsComponent>(Town).Filled[1], 18);
  CHECK_EQ(A.get<CityBuildingsComponent>(Town).Idle[kUnskilled], 32);
  CHECK_NE(HashSimulation(A), HashSimulation(B));
  WorkBuildings(&B);
  CHECK_EQ(HashSimulation(A), HashSimulation(B));
}

TEST_CASE("Construction - a finished project adds its levels, and a project "
          "with none adds none") {
  entt::registry Registry;
  const entt::entity Town = Registry.create();
  Registry.emplace<CityPopulationComponent>(Town);
  auto& Buildings = Registry.emplace<CityBuildingsComponent>(
      Town, StartingBuildings(Camps(), Forest(4)));
  auto& Projects = Registry.emplace<CityProjectsComponent>(Town);
  CityProjectSpec Plain = Workshop();
  Plain.Name = "plain";
  Plain.Levels.clear();
  Projects.Available = {Workshop(), Plain};
  REQUIRE(Projects.Start("workshop"));
  for (int i = 0; i < 20; ++i) AdvanceCityProjects(&Registry);
  CHECK_EQ(Buildings.Levels[1], 11);

  REQUIRE(Projects.Start("plain"));
  for (int i = 0; i < 20; ++i) AdvanceCityProjects(&Registry);
  CHECK_EQ(Buildings.Levels[1], 11);
  // and no more than the land allows
  REQUIRE(Projects.Start("workshop"));
  for (int i = 0; i < 20; ++i) AdvanceCityProjects(&Registry);
  CHECK_EQ(Buildings.Levels[1], 12);
}

// -------------------------------------------------------- the materials

TEST_CASE("Construction - starting a project takes its materials from the "
          "city's stock, and it isn't started while the stock is short") {
  TownWorld World;
  const entt::entity Town = World.Found();
  World.Stock(Town)[kStone] = 4;
  World.Stock(Town)[kBones] = 1;
  World.Factory.Apply(StartCityProjectCommand(1, "workshop"));
  CHECK_EQ(World.Registry.get<CityProjectsComponent>(Town).Active, -1);
  CHECK_EQ(World.Stock(Town)[kStone], 4);
  CHECK_EQ(MoneyOf(World.Registry, 1), 100);

  World.Stock(Town)[kBones] = 3;
  World.Factory.Apply(StartCityProjectCommand(1, "workshop"));
  CHECK_EQ(World.Registry.get<CityProjectsComponent>(Town).Active, 0);
  CHECK_EQ(World.Stock(Town)[kStone], 0);
  CHECK_EQ(World.Stock(Town)[kBones], 1);
  CHECK_EQ(MoneyOf(World.Registry, 1), 90);

  // nor again while it is under way, taking nothing
  World.Stock(Town)[kStone] = 4;
  World.Factory.Apply(StartCityProjectCommand(1, "workshop"));
  CHECK_EQ(World.Stock(Town)[kStone], 4);
  CHECK_EQ(MoneyOf(World.Registry, 1), 90);
}

TEST_CASE("Construction - a city's market wants a tenth of each project's "
          "materials a minute, so it keeps enough to build with") {
  TownWorld World;
  const entt::entity Town = World.Found();
  World.Stock(Town)[kStone] = 50;
  WorkBuildings(&World.Registry);
  const CityStockComponent& Stock =
      World.Registry.get<CityStockComponent>(Town);
  // 4 stone is 0.4 a minute: 4 kept, the rest sold
  CHECK_EQ(Stock.Demand[kStone], 40);
  CHECK_EQ(Stock.Demand[kBones], 20);
  CHECK_EQ(Stock.Stock[kStone], 4);
}

// --------------------------------------------------------- the blueprint

TEST_CASE("Construction - a blueprint's buildings, materials and project "
          "levels are read, and none without them") {
  std::string Why;
  const std::optional<EntityCatalogue> Read = CatalogueWith(
      TestWorkshop(), &Why);
  REQUIRE_MESSAGE(Read.has_value(), Why);
  const EntityBlueprint* Town = Read->Find("town");
  CHECK(Town->Projects[0] == Workshop());
  const BuildingSpec& Lumberjack = Town->Buildings.Buildings[0];
  CHECK_EQ(Lumberjack.Land[kForest], 300);
  CHECK_EQ(Lumberjack.Staff[kUnskilled], 1);
  CHECK_FALSE(Lumberjack.HasLevels);
  CHECK_EQ(Town->Buildings.LandStart, 50);

  const std::optional<EntityCatalogue> Bare = CatalogueWith(
      R"(, "projects": [ { "name": "h", "label": "H", "seconds": 1,
      "capacity": 1 } ])" + TestBuildings(R"("land_start": 20, )"),
      &Why);
  REQUIRE_MESSAGE(Bare.has_value(), Why);
  CHECK(Bare->Find("town")->Projects[0].Materials.empty());
  CHECK(Bare->Find("town")->Projects[0].Levels.empty());
  CHECK_EQ(Bare->Find("town")->Buildings.LandStart, 20);
}

TEST_CASE("Construction - a blueprint's buildings, materials and levels are "
          "refused when they can't be used") {
  const std::string Project =
      TestBuildings() + R"(, "projects": [ { "name": "h", "label": "H",
      "seconds": 1, "capacity": 1, )";
  CHECK(RefusedSaying(Project + R"("materials": 3 } ])", "not an object"));
  CHECK(RefusedSaying(Project + R"("materials": { "gold": 1 } } ])",
                      "gold"));
  CHECK(RefusedSaying(Project + R"("materials": { "stone": -1 } } ])",
                      "out of range"));
  CHECK(RefusedSaying(Project + R"("levels": 3 } ])", "not an object"));
  CHECK(RefusedSaying(Project + R"("levels": { "baker": 1 } } ])", "baker"));
  CHECK(RefusedSaying(Project + R"("levels": { "lumberjack": 0 } } ])",
                      "out of range"));
  CHECK(RefusedSaying(Project + R"("levels": { "lumberjack": "a" } } ])",
                      "out of range"));
  CHECK(RefusedSaying(TestBuildings(R"("land_start": 101, )"),
                      "land_start"));
  const std::string Building =
      R"(, "buildings": { "rings": 0, "list": [ { "name": "b", "label": "B", )";
  CHECK(RefusedSaying(Building + R"("levels": 1 } ] })", "staff"));
  CHECK(RefusedSaying(Building + R"("staff": { "unskilled": 0 }, "levels": 1 } ] })",
                      "employ no one"));
  CHECK(RefusedSaying(Building + R"("staff": { "serfs": 1 }, "levels": 1 } ] })",
                      "serfs"));
  CHECK(RefusedSaying(Building + R"("staff": { "unskilled": 1 } } ] })",
                      "\"levels\", \"land\" or both"));
  CHECK(RefusedSaying(Building + R"("staff": { "unskilled": 1 },
      "land": { "Lava": 1 } } ] })", "Lava"));
  CHECK(RefusedSaying(Building + R"("staff": { "unskilled": 1 },
      "levels": -1 } ] })", "out of range"));
}

TEST_CASE("Construction - a city's buildings, and its projects' materials "
          "and levels, go over the wire with its command") {
  SpawnCityCommand Town("n", "", "e", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
                        {BiomeType::Plains}, 30, 2);
  Town.Buildings = Camps();
  Town.Buildings.LandStart = 70;
  Town.Projects = {Workshop()};
  std::vector<uint8_t> Wire;
  CommandCodec::Encode(QueuedCommand{1, 2, 0, Town}, &Wire);
  size_t Offset = 0;
  const std::optional<QueuedCommand> Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  const auto& City = std::get<SpawnCityCommand>(Got->Command);
  CHECK_EQ(City.Buildings.LandStart, 70);
  CHECK(City.Buildings.Buildings == Camps().Buildings);
  REQUIRE_EQ(City.Projects.size(), 1u);
  CHECK(City.Projects[0] == Workshop());
}

// ------------------------------------------------------- source and use

TEST_CASE("Construction - a catalogue is held to every good being made by a "
          "building and used by something, naming the first that isn't") {
  std::string Why;
  // nothing makes or uses anything
  const std::optional<EntityCatalogue> Idle = CatalogueWith("", &Why);
  REQUIRE_MESSAGE(Idle.has_value(), Why);
  CHECK_FALSE(EveryGoodMadeAndUsed(*Idle, &Why));
  CHECK_EQ(Why, "wood is made by no building");

  // a building makes every good, but nothing uses armour
  std::string Makes;
  std::string Uses;
  const std::vector<ResourceSpec> Goods = TestGoods();
  for (std::size_t r = 0; r < Goods.size(); ++r) {
    Makes += (r ? ", \"" : "\"") + Goods[r].Key + "\": 1";
    if (Goods[r].Key != "armour") {
      Uses += (Uses.empty() ? "\"" : ", \"") + Goods[r].Key + "\": 1";
    }
  }
  const std::string Buildings =
      R"(, "buildings": { "rings": 0, "list": [ { "name": "all",
      "label": "ALL", "staff": { "unskilled": 1 }, "levels": 1,
      "per_minute": { )" +
      Makes + " }, \"inputs\": { " + Uses + " } } ] }";
  const std::optional<EntityCatalogue> Unused = CatalogueWith(Buildings, &Why);
  REQUIRE_MESSAGE(Unused.has_value(), Why);
  CHECK_FALSE(EveryGoodMadeAndUsed(*Unused, &Why));
  CHECK_EQ(Why, "armour is used by nothing");

  // and a project's materials count as a use
  const std::optional<EntityCatalogue> Used = CatalogueWith(
      Buildings + R"(, "projects": [ { "name": "h", "label": "H", "seconds": 1,
      "capacity": 1, "materials": { "armour": 1 } } ])",
      &Why);
  REQUIRE_MESSAGE(Used.has_value(), Why);
  CHECK(EveryGoodMadeAndUsed(*Used, &Why));
}

TEST_CASE("Construction - the game's goods are all made and used, its city "
          "builds with stone and bones and its projects add levels") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  CHECK(EveryGoodMadeAndUsed(*Game, &Why));
  const EntityBlueprint* City = Game->Find("city");
  REQUIRE(City != nullptr);
  const std::optional<std::size_t> Stone = FindResource(Game->Resources(),
                                                        "stone");
  const std::optional<std::size_t> Bones = FindResource(Game->Resources(),
                                                        "bones");
  REQUIRE(Stone.has_value());
  REQUIRE(Bones.has_value());
  REQUIRE_FALSE(City->Projects.empty());
  CHECK_GT(City->Projects[0].Materials[*Stone], 0);
  CHECK_GT(City->Projects[0].Materials[*Bones], 0);
  bool AddsLevels = false;
  for (const CityProjectSpec& Project : City->Projects) {
    AddsLevels = AddsLevels || !Project.Levels.empty();
  }
  CHECK(AddsLevels);
}
