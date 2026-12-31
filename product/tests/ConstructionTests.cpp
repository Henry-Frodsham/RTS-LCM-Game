// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <optional>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "DetachedRenderQueue.h"
#include "TestPlayerInbox.h"
#include "TestResources.h"
#include "engine/core/ErrorReporter.h"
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
constexpr auto kPeasants = static_cast<std::size_t>(SocialClass::Peasants);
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
  Lumberjack.Staff[static_cast<std::size_t>(SocialClass::Peasants)] = 1;
  Lumberjack.Land[kForest] = 300;
  Spec.Buildings = {Guard, Lumberjack};
  return Spec;
}

BiomeCounts Forest(int32_t Tiles = 1) {
  BiomeCounts Land{};
  Land[kForest] = Tiles;
  return Land;
}

// a project of 2 points costing 10, adding 5 lumber camp levels
CityProjectSpec Workshop() {
  CityProjectSpec Spec{"workshop", "WORKSHOP", 2, 0, 10};
  Spec.Levels = {{"lumberjack", 5}};
  return Spec;
}

// Points of construction done towards City's project
void Build(entt::registry* Registry, entt::entity City, int32_t Points) {
  Registry->get<CityBuildingsComponent>(City).Built +=
      int64_t{Points} * kWorkPerUnit;
  AdvanceCityProjects(Registry);
}

// 2 levels of a builders' yard, each a builder making 1.5 points a minute
// from half a stone
BuildingsSpec Yard() {
  BuildingSpec Builder;
  Builder.Name = Builder.Label = "yard";
  Builder.Staff[static_cast<std::size_t>(SocialClass::Peasants)] = 1;
  Builder.Levels = 2;
  Builder.Construction = 150;
  Builder.PerMinute = Builder.Upkeep = Rates();
  Builder.Inputs = Rates({{kStone, 50}});
  BuildingsSpec Spec;
  Spec.Buildings = {Builder};
  return Spec;
}

// a placed town of 2 peasants with a builders' yard, Stone in stock, and
// a 3 point project to build, owned by player 1
entt::entity YardTown(entt::registry* Registry, int32_t Stone) {
  const entt::entity Town = Registry->create();
  Registry->emplace<TransformComponent>(Town, Vec3::UnitY(), Vec3::UnitY());
  Registry->emplace<OwnershipComponent>(Town, 1);
  CityPopulationComponent People;
  People.Heads[kPeasants] = 2;
  Registry->emplace<CityPopulationComponent>(Town, People);
  // kept back, so the market doesn't let it go before it is wanted
  CityStockComponent Stock = StartingStock(TestGoods(), kNoStorageLimit, Stone);
  Registry->emplace<CityStockComponent>(Town, Stock);
  Registry->emplace<CityBuildingsComponent>(Town,
                                            StartingBuildings(Yard(), {}));
  auto& Projects = Registry->emplace<CityProjectsComponent>(Town);
  Projects.Available = {{"hall", "HALL", 3, 0}};
  return Town;
}

// a tick of the world's economy, as WorldManager::Tick has it
std::vector<entt::entity> Tick(entt::registry* Registry) {
  WorkBuildings(Registry);
  return AdvanceCityProjects(Registry);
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
      "seconds_per_person": 10, "mix": { "peasants": 100 } } )" +
          Extra + " } ] }",
      Why);
}

// a blueprint's buildings, with Extra (JSON) after its list
std::string TestBuildings(const std::string& Extra = "") {
  return R"(, "buildings": { "rings": 0, )" + Extra + R"("list": [
      { "name": "lumberjack", "label": "lumberjack",
        "staff": { "peasants": 1 }, "land": { "Forest": 3 } } ] })";
}

// Workshop() as a blueprint's projects, with the buildings it adds to
std::string TestWorkshop() {
  return TestBuildings() + R"(, "projects": [ { "name": "workshop",
      "label": "WORKSHOP", "points": 2, "capacity": 0, "cost": 10,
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
  CHECK_EQ(City.Places(1, kPeasants), 8);
  CHECK_EQ(City.Places(1, static_cast<std::size_t>(SocialClass::Skilled)), 0);
  // with no land at all it has none, and starts at none
  CHECK_EQ(StartingBuildings(Spec, {}).Levels, std::vector<int32_t>{2, 0});
}

TEST_CASE("Construction - a coastal building has no cap on the coast, and "
          "none at all off it, whatever sea is in its land") {
  BuildingSpec Port;
  Port.Coastal = true;
  Port.Staff[kPeasants] = 1;
  BiomeCounts Shore{};
  Shore[static_cast<std::size_t>(BiomeType::Ocean)] = 1;
  CHECK_EQ(MaxLevels(Port, Forest(9), true), kNoLevelCap);
  CHECK_EQ(MaxLevels(Port, {}, true), kNoLevelCap);
  CHECK_EQ(MaxLevels(Port, Shore, false), 0);
  CHECK_EQ(MaxLevels(Port, Forest(9)), 0);
  CHECK_EQ(MaxLevels(Port, {}), 0);
  // it isn't a land building, so it starts at its own levels
  CHECK_FALSE(Port.IsLand());
  BuildingsSpec Spec;
  Spec.Buildings = {Port};
  CHECK_EQ(StartingBuildings(Spec, {}, nullptr, true).Levels,
           std::vector<int32_t>{0});
  CHECK_EQ(StartingBuildings(Spec, {}, nullptr, true).MaxLevels,
           std::vector<int32_t>{kNoLevelCap});
  CHECK_EQ(StartingBuildings(Spec, Shore).MaxLevels, std::vector<int32_t>{0});
  CHECK_EQ(StartingBuildings(Spec, Forest(9)).MaxLevels,
           std::vector<int32_t>{0});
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
    People.Heads[kPeasants] = 50;
    World->emplace<CityPopulationComponent>(Town, People);
    World->emplace<CityStockComponent>(Town, StartingStock(TestGoods()));
    World->emplace<CityBuildingsComponent>(
        Town, StartingBuildings(Camps(), Forest(12)));
  }
  WorkBuildings(&A);
  const entt::entity Town = A.view<CityBuildingsComponent>().front();
  // 18 of 36 levels, a head each
  CHECK_EQ(A.get<CityBuildingsComponent>(Town).Filled[1], 18);
  CHECK_EQ(A.get<CityBuildingsComponent>(Town).Idle[kPeasants], 32);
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
  Build(&Registry, Town, 1);
  CHECK_EQ(Buildings.Levels[1], 6);
  Build(&Registry, Town, 1);
  CHECK_EQ(Buildings.Levels[1], 11);

  REQUIRE(Projects.Start("plain"));
  Build(&Registry, Town, 2);
  CHECK_EQ(Buildings.Levels[1], 11);
  // and no more than the land allows
  REQUIRE(Projects.Start("workshop"));
  Build(&Registry, Town, 2);
  CHECK_EQ(Buildings.Levels[1], 12);
}

// ----------------------------------------------------- the construction

TEST_CASE("Construction - builders work only while a project is under way, "
          "making its points from their inputs until it is done") {
  entt::registry Registry;
  const entt::entity Town = YardTown(&Registry, 9);
  const CityBuildingsComponent& Yard =
      Registry.get<CityBuildingsComponent>(Town);
  Tick(&Registry);
  CHECK_EQ(Yard.Filled[0], 0);
  CHECK_EQ(Registry.get<CityStockComponent>(Town).Demand[kStone], 0);

  // 2 builders make 3 points a minute, using up a stone
  auto& Projects = Registry.get<CityProjectsComponent>(Town);
  REQUIRE(Projects.Start("hall"));
  for (int i = 1; i < 1200; ++i) CHECK(Tick(&Registry).empty());
  CHECK_EQ(Yard.Filled[0], 2);
  CHECK_EQ(Registry.get<CityStockComponent>(Town).Demand[kStone], 100);
  CHECK_EQ(Projects.Percent(), 99);
  CHECK_EQ(Tick(&Registry).size(), 1u);
  CHECK_EQ(Projects.Active, -1);
  CHECK_EQ(Registry.get<CityStockComponent>(Town).Stock[kStone], 8);
  // and are let go once it is done
  Tick(&Registry);
  CHECK_EQ(Yard.Filled[0], 0);
}

TEST_CASE("Construction - builders without their materials build nothing, "
          "and their owner still pays them") {
  entt::registry Registry;
  const entt::entity Town = YardTown(&Registry, 0);
  Registry.get<CityPopulationComponent>(Town).Wages[kPeasants] = 100;
  REQUIRE(Registry.get<CityProjectsComponent>(Town).Start("hall"));
  for (int i = 0; i < 1200; ++i) Tick(&Registry);
  CHECK_EQ(Registry.get<CityProjectsComponent>(Town).Percent(), 0);
  CHECK_EQ(Registry.get<CityBuildingsComponent>(Town).Filled[0], 2);
  CHECK_LT(MoneyOf(Registry, 1), 0);
}

TEST_CASE("Construction - starting a project costs its money, and it isn't "
          "started again while it is under way") {
  TownWorld World;
  const entt::entity Town = World.Found();
  World.Factory.Apply(StartCityProjectCommand(1, "workshop"));
  CHECK_EQ(World.Registry.get<CityProjectsComponent>(Town).Active, 0);
  CHECK_EQ(MoneyOf(World.Registry, 1), 90);
  World.Factory.Apply(StartCityProjectCommand(1, "workshop"));
  CHECK_EQ(MoneyOf(World.Registry, 1), 90);
}

// --------------------------------------------------------- the blueprint

TEST_CASE("Construction - a blueprint's buildings, their construction and "
          "project levels are read, and none without them") {
  std::string Why;
  const std::optional<EntityCatalogue> Read = CatalogueWith(
      TestWorkshop(), &Why);
  REQUIRE_MESSAGE(Read.has_value(), Why);
  const EntityBlueprint* Town = Read->Find("town");
  CHECK(Town->Projects[0] == Workshop());
  const BuildingSpec& Lumberjack = Town->Buildings.Buildings[0];
  CHECK_EQ(Lumberjack.Land[kForest], 300);
  CHECK_EQ(Lumberjack.Staff[kPeasants], 1);
  CHECK_FALSE(Lumberjack.HasLevels);
  CHECK_EQ(Lumberjack.Construction, 0);
  CHECK_EQ(Town->Buildings.LandStart, 50);

  const std::optional<EntityCatalogue> Bare = CatalogueWith(
      R"(, "projects": [ { "name": "h", "label": "H", "points": 1,
      "capacity": 1 } ])" + TestBuildings(R"("land_start": 20, )"),
      &Why);
  REQUIRE_MESSAGE(Bare.has_value(), Why);
  CHECK(Bare->Find("town")->Projects[0].Levels.empty());
  CHECK_EQ(Bare->Find("town")->Buildings.LandStart, 20);

  const std::optional<EntityCatalogue> Yard = CatalogueWith(
      R"(, "buildings": { "rings": 0, "list": [ { "name": "yard",
      "label": "YARD", "staff": { "peasants": 1 }, "levels": 1,
      "construction": 1.25, "inputs": { "stone": 0.5 } } ] })",
      &Why);
  REQUIRE_MESSAGE(Yard.has_value(), Why);
  CHECK_EQ(Yard->Find("town")->Buildings.Buildings[0].Construction, 125);
}

TEST_CASE("Construction - a blueprint's buildings, construction and levels "
          "are refused when they can't be used") {
  const std::string Project =
      TestBuildings() + R"(, "projects": [ { "name": "h", "label": "H",
      "points": 1, "capacity": 1, )";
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
  CHECK(RefusedSaying(Building + R"("staff": { "peasants": 0 }, "levels": 1 } ] })",
                      "employ no one"));
  CHECK(RefusedSaying(Building + R"("staff": { "serfs": 1 }, "levels": 1 } ] })",
                      "serfs"));
  CHECK(RefusedSaying(Building + R"("staff": { "peasants": 1 } } ] })",
                      "\"levels\", \"land\" or both"));
  CHECK(RefusedSaying(Building + R"("staff": { "peasants": 1 },
      "land": { "Lava": 1 } } ] })", "Lava"));
  CHECK(RefusedSaying(Building + R"("staff": { "peasants": 1 },
      "levels": -1 } ] })", "out of range"));
  CHECK(RefusedSaying(Building + R"("staff": { "peasants": 1 },
      "levels": 1, "construction": -1 } ] })", "construction"));
  CHECK(RefusedSaying(Building + R"("staff": { "peasants": 1 },
      "levels": 1, "construction": "lots" } ] })", "wrong type"));
}

TEST_CASE("Construction - a city's buildings, their construction, and its "
          "projects' points and levels go over the wire with its command") {
  SpawnCityCommand Town("n", "", "e", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
                        {BiomeType::Plains}, 30, 2);
  Town.Buildings = Camps();
  Town.Buildings.Buildings[0].Construction = 175;
  Town.Buildings.LandStart = 70;
  Town.Projects = {Workshop()};
  std::vector<uint8_t> Wire;
  CommandCodec::Encode(QueuedCommand{1, 2, 0, Town}, &Wire);
  size_t Offset = 0;
  const std::optional<QueuedCommand> Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  const auto& City = std::get<SpawnCityCommand>(Got->Command);
  CHECK_EQ(City.Buildings.LandStart, 70);
  CHECK(City.Buildings.Buildings == Town.Buildings.Buildings);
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
      "label": "ALL", "staff": { "peasants": 1 }, "levels": 1,
      "per_minute": { )" +
      Makes + " }, \"inputs\": { " + Uses + " } } ] }";
  const std::optional<EntityCatalogue> Unused = CatalogueWith(Buildings, &Why);
  REQUIRE_MESSAGE(Unused.has_value(), Why);
  CHECK_FALSE(EveryGoodMadeAndUsed(*Unused, &Why));
  CHECK_EQ(Why, "armour is used by nothing");
}

TEST_CASE("Construction - the game's goods are all made and used, its "
          "builders build with stone and bones and its projects add levels") {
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
  bool Builds = false;
  for (const BuildingSpec& Building : City->Buildings.Buildings) {
    if (Building.Construction <= 0) continue;
    Builds = true;
    CHECK_GT(Building.Inputs[*Stone], 0);
    CHECK_GT(Building.Inputs[*Bones], 0);
  }
  CHECK(Builds);
  REQUIRE_FALSE(City->Projects.empty());
  bool AddsLevels = false;
  for (const CityProjectSpec& Project : City->Projects) {
    CHECK_GT(Project.Points, 0);
    AddsLevels = AddsLevels || !Project.Levels.empty();
  }
  CHECK(AddsLevels);
}

// ------------------------------------------------- what building costs

TEST_CASE("Construction - a city's constructors price a point at what it "
          "cost them and a margin, and ask the data's cost without them") {
  CityBuildingsComponent City = StartingBuildings(Yard(), {});
  // nothing made yet: the data's cost
  CHECK_EQ(ConstructionPrice(City, 5, 77), 77);
  City.PointCost = 2 * kMoneyPerCoin;
  // 5 points at 2 coins and a fifth over, rounded up
  CHECK_EQ(ConstructionPrice(City, 5, 77), 12);
  CHECK_EQ(ConstructionPrice(City, 1, 77), 3);
  // a thing that takes no construction has no price to ask
  CHECK_EQ(ConstructionPrice(City, 0, 77), 77);
  // and builders that are all gone ask nothing of their last work
  City.Levels[0] = 0;
  CHECK_EQ(ConstructionPrice(City, 5, 77), 77);
}

TEST_CASE("Construction - paying constructors sets the fee aside against "
          "the points to build, and keeps nothing for a city without them") {
  CityBuildingsComponent City = StartingBuildings(Yard(), {});
  PayConstructors(&City, 10, 4);
  CHECK_EQ(City.Escrow, 10 * kMoneyPerCoin);
  CHECK_EQ(City.Unbuilt, 4 * kWorkPerUnit);
  PayConstructors(&City, 5, 2);
  CHECK_EQ(City.Escrow, 15 * kMoneyPerCoin);
  CHECK_EQ(City.Unbuilt, 6 * kWorkPerUnit);
  PayConstructors(&City, 0, 3);
  PayConstructors(&City, -5, 3);
  CHECK_EQ(City.Escrow, 15 * kMoneyPerCoin);
  CHECK_EQ(City.Unbuilt, 6 * kWorkPerUnit);
  CityBuildingsComponent Bare = StartingBuildings(Yard(), {});
  Bare.Levels[0] = 0;
  PayConstructors(&Bare, 10, 4);
  CHECK_EQ(Bare.Escrow, 0);
  CHECK_EQ(Bare.Unbuilt, 0);
}

TEST_CASE("Construction - builders are paid the fee evenly as the work is "
          "done, all of it by the last") {
  entt::registry Registry;
  const entt::entity Town = YardTown(&Registry, 9);
  auto& Buildings = Registry.get<CityBuildingsComponent>(Town);
  Registry.get<CityPopulationComponent>(Town).Wages[kPeasants] = 100;
  PayConstructors(&Buildings, 12, 3);
  REQUIRE(Registry.get<CityProjectsComponent>(Town).Start("hall"));
  // nothing is paid before any work is done
  CHECK_EQ(Buildings.Escrow, 12 * kMoneyPerCoin);
  int64_t Last = Buildings.Escrow;
  int Paid = 0;
  for (int i = 0; i < 1300 && Registry.get<CityProjectsComponent>(Town).Active
                                    >= 0;
       ++i) {
    Tick(&Registry);
    // never more than before, and what is left is in step with the work
    CHECK_LE(Buildings.Escrow, Last);
    if (Buildings.Escrow < Last) ++Paid;
    Last = Buildings.Escrow;
    if (Buildings.Unbuilt > 0) {
      CHECK_LE(std::abs(Buildings.Escrow * 3 * kWorkPerUnit -
                        Buildings.Unbuilt * 12 * kMoneyPerCoin),
               3 * kWorkPerUnit + 12 * kMoneyPerCoin);
    }
  }
  CHECK_EQ(Registry.get<CityProjectsComponent>(Town).Active, -1);
  // over many turns, not in one
  CHECK_GT(Paid, 10);
  CHECK_EQ(Buildings.Escrow, 0);
  CHECK_EQ(Buildings.Unbuilt, 0);
}

TEST_CASE("Construction - what caravans bring in is paid out a minute's "
          "share a turn, a loss as it is a profit") {
  entt::registry Registry;
  const entt::entity Town = YardTown(&Registry, 9);
  auto& Buildings = Registry.get<CityBuildingsComponent>(Town);
  for (const int64_t Brought : {600 * kMoneyPerCoin, -600 * kMoneyPerCoin}) {
    Buildings.Traded[0] = Brought;
    Buildings.Stream[0] = 0;
    Tick(&Registry);
    // taken in, and only a share of it paid
    CHECK_EQ(Buildings.Traded[0], 0);
    CHECK_LT(std::abs(Buildings.Stream[0]), std::abs(Brought));
    CHECK_GT(std::abs(Buildings.Stream[0]), std::abs(Brought) / 2);
    CHECK_EQ(Buildings.Profit[0] > 0, Brought > 0);
    // and each turn pays less than all that is left, so it runs down
    int64_t Left = std::abs(Buildings.Stream[0]);
    for (int i = 0; i < 100; ++i) {
      Tick(&Registry);
      CHECK_LT(std::abs(Buildings.Stream[0]), Left);
      Left = std::abs(Buildings.Stream[0]);
    }
  }
}

TEST_CASE("Construction - a turn of building sets what a point costs, and "
          "funding a project pays its constructors the price") {
  entt::registry Registry;
  const entt::entity Town = YardTown(&Registry, 9);
  Registry.get<CityPopulationComponent>(Town).Wages[kPeasants] = 100;
  const CityBuildingsComponent& Yard =
      Registry.get<CityBuildingsComponent>(Town);
  CHECK_EQ(Yard.PointCost, 0);
  REQUIRE(Registry.get<CityProjectsComponent>(Town).Start("hall"));
  Tick(&Registry);
  // 2 builders at 100 wages make 3 points a minute
  CHECK_GT(Yard.PointCost, 0);
  const int64_t Cost = Yard.PointCost;
  CHECK_EQ(ConstructionPrice(Yard, 3, 0),
           (3 * (Cost * 120 / 100) + kMoneyPerCoin - 1) / kMoneyPerCoin);
  // it is kept for as long as nothing is being built
  for (int i = 0; i < 1300; ++i) Tick(&Registry);
  CHECK_EQ(Registry.get<CityProjectsComponent>(Town).Active, -1);
  CHECK_GT(Yard.PointCost, 0);
}

TEST_CASE("Construction - a project is paid for at its constructors' price, "
          "and what it cost reaches them") {
  TownWorld World;
  const entt::entity Town = World.Found();
  auto& Buildings = World.Registry.get<CityBuildingsComponent>(Town);
  // the town has no builders, so it asks the data's cost
  CHECK_EQ(ConstructionPrice(Buildings, 2, 10), 10);
  World.Factory.Apply(StartCityProjectCommand(1, "workshop"));
  CHECK_EQ(MoneyOf(World.Registry, 1), 90);
  for (const int64_t Paid : Buildings.Traded) CHECK_EQ(Paid, 0);
}
