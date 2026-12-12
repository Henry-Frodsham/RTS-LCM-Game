// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <numeric>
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
#include "sim/CityJobs.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/ECSHelper.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"

// construction and growing slots: projects that take materials from a
// city's stock and add job slots, slots that grow with a city's people, the
// market keeping enough to build with, and every good of the game made and
// used by something

namespace {
constexpr auto kUnskilled = static_cast<std::size_t>(SocialClass::Unskilled);
constexpr auto kForest = static_cast<std::size_t>(BiomeType::Forest);

// 10 slots to begin with and 20 more for every 100 people: 2 guards, then
// lumberjacks on forest
JobsSpec Growing() {
  JobsSpec Spec;
  Spec.Slots = 10;
  Spec.PerHundred = 20;
  JobSpec Guard;
  Guard.Name = Guard.Label = "guard";
  Guard.Class = SocialClass::Garrison;
  Guard.Fixed = 2;
  JobSpec Lumberjack;
  Lumberjack.Name = Lumberjack.Label = "lumberjack";
  Lumberjack.Class = SocialClass::Unskilled;
  Lumberjack.Weights[kForest] = 1;
  Spec.Jobs = {Guard, Lumberjack};
  return Spec;
}

BiomeCounts Forest() {
  BiomeCounts Land{};
  Land[kForest] = 1;
  return Land;
}

int32_t Sum(const std::vector<int32_t>& Counts) {
  return std::accumulate(Counts.begin(), Counts.end(), int32_t{0});
}

// a project taking 4 stone and 2 bones, adding 5 slots in a second
CityProjectSpec Workshop() {
  CityProjectSpec Spec{"workshop", "WORKSHOP", 1.f, 0, 10};
  Spec.Materials = Rates({{kStone, 4}, {kBones, 2}});
  Spec.Slots = 5;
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

// Workshop() as a blueprint's projects
std::string TestWorkshop() {
  return R"(, "projects": [ { "name": "workshop", "label": "WORKSHOP",
      "seconds": 1, "capacity": 0, "cost": 10,
      "materials": { "stone": 4, "bones": 2 }, "slots": 5 } ])";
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

// ------------------------------------------------------------ the slots

TEST_CASE("Construction - a city's slots grow and shrink with its people, "
          "fixed jobs first and the rest by its land") {
  CityJobsComponent City = StartingJobs(Growing(), Forest());
  CHECK_EQ(City.Slots, std::vector<int32_t>{2, 8});
  GrowJobs(&City, 100);
  CHECK_EQ(City.SlotTotal, 30);
  CHECK_EQ(City.Slots, std::vector<int32_t>{2, 28});
  // 20 for every 100, rounded down
  GrowJobs(&City, 149);
  CHECK_EQ(City.Slots, std::vector<int32_t>{2, 37});
  GrowJobs(&City, 0);
  CHECK_EQ(City.Slots, std::vector<int32_t>{2, 8});
  GrowJobs(&City, -50);
  CHECK_EQ(City.Slots, std::vector<int32_t>{2, 8});
  // without a PerHundred they never grow
  CityJobsComponent Fixed = StartingJobs({}, Forest());
  GrowJobs(&Fixed, 1000);
  CHECK(Fixed.Slots.empty());
  CHECK_EQ(Fixed.SlotTotal, 0);
}

TEST_CASE("Construction - a city's work grows its slots with its people, "
          "and the state hash sees them") {
  entt::registry A;
  entt::registry B;
  for (entt::registry* World : {&A, &B}) {
    const entt::entity Town = World->create();
    World->emplace<TransformComponent>(Town, Vec3::UnitY(), Vec3::UnitY());
    CityPopulationComponent People;
    People.Heads[kUnskilled] = 50;
    World->emplace<CityPopulationComponent>(Town, People);
    World->emplace<CityStockComponent>(Town, StartingStock(TestGoods()));
    World->emplace<CityJobsComponent>(Town, StartingJobs(Growing(), Forest()));
  }
  WorkJobs(&A);
  const entt::entity Town = A.view<CityJobsComponent>().front();
  CHECK_EQ(Sum(A.get<CityJobsComponent>(Town).Slots), 20);
  CHECK_EQ(A.get<CityJobsComponent>(Town).Filled[1], 18);
  CHECK_NE(HashSimulation(A), HashSimulation(B));
  WorkJobs(&B);
  CHECK_EQ(HashSimulation(A), HashSimulation(B));
}

TEST_CASE("Construction - a finished project adds its slots, and a project "
          "with none adds none") {
  entt::registry Registry;
  const entt::entity Town = Registry.create();
  Registry.emplace<CityPopulationComponent>(Town);
  auto& Jobs = Registry.emplace<CityJobsComponent>(
      Town, StartingJobs(Growing(), Forest()));
  auto& Projects = Registry.emplace<CityProjectsComponent>(Town);
  CityProjectSpec Plain = Workshop();
  Plain.Name = "plain";
  Plain.Slots = 0;
  Projects.Available = {Workshop(), Plain};
  REQUIRE(Projects.Start("workshop"));
  for (int i = 0; i < 20; ++i) AdvanceCityProjects(&Registry);
  CHECK_EQ(Jobs.BaseSlots, 15);
  GrowJobs(&Jobs, 0);
  CHECK_EQ(Jobs.Slots, std::vector<int32_t>{2, 13});

  REQUIRE(Projects.Start("plain"));
  for (int i = 0; i < 20; ++i) AdvanceCityProjects(&Registry);
  CHECK_EQ(Jobs.BaseSlots, 15);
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
  WorkJobs(&World.Registry);
  const CityStockComponent& Stock =
      World.Registry.get<CityStockComponent>(Town);
  // 4 stone is 0.4 a minute: 4 kept, the rest sold
  CHECK_EQ(Stock.Demand[kStone], 40);
  CHECK_EQ(Stock.Demand[kBones], 20);
  CHECK_EQ(Stock.Stock[kStone], 4);
}

// --------------------------------------------------------- the blueprint

TEST_CASE("Construction - a blueprint's materials, project slots and slots "
          "per hundred are read, and none without them") {
  std::string Why;
  const std::optional<EntityCatalogue> Read = CatalogueWith(
      TestWorkshop() + R"(, "jobs": { "slots": 10, "per_hundred": 20,
      "rings": 1, "list": [] })",
      &Why);
  REQUIRE_MESSAGE(Read.has_value(), Why);
  const EntityBlueprint* Town = Read->Find("town");
  CHECK(Town->Projects[0] == Workshop());
  CHECK_EQ(Town->Jobs.PerHundred, 20);

  const std::optional<EntityCatalogue> Bare = CatalogueWith(
      R"(, "projects": [ { "name": "h", "label": "H", "seconds": 1,
      "capacity": 1 } ], "jobs": { "slots": 1, "rings": 0, "list": [] })",
      &Why);
  REQUIRE_MESSAGE(Bare.has_value(), Why);
  CHECK(Bare->Find("town")->Projects[0].Materials.empty());
  CHECK_EQ(Bare->Find("town")->Projects[0].Slots, 0);
  CHECK_EQ(Bare->Find("town")->Jobs.PerHundred, 0);
}

TEST_CASE("Construction - a blueprint's materials, slots and slots per "
          "hundred are refused when they can't be used") {
  const std::string Project =
      R"(, "projects": [ { "name": "h", "label": "H", "seconds": 1,
      "capacity": 1, )";
  CHECK(RefusedSaying(Project + R"("materials": 3 } ])", "not an object"));
  CHECK(RefusedSaying(Project + R"("materials": { "gold": 1 } } ])",
                      "gold"));
  CHECK(RefusedSaying(Project + R"("materials": { "stone": -1 } } ])",
                      "out of range"));
  CHECK(RefusedSaying(Project + R"("slots": -1 } ])", "slots"));
  CHECK(RefusedSaying(Project + R"("slots": "many" } ])", "wrong type"));
  const std::string Jobs = R"(, "jobs": { "slots": 1, "rings": 0, )";
  CHECK(RefusedSaying(Jobs + R"("per_hundred": 101, "list": [] })",
                      "per_hundred"));
  CHECK(RefusedSaying(Jobs + R"("per_hundred": -1, "list": [] })",
                      "per_hundred"));
}

TEST_CASE("Construction - a city's slots per hundred, and its projects' "
          "materials and slots, go over the wire with its command") {
  SpawnCityCommand Town("n", "", "e", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
                        {BiomeType::Plains}, 30, 2);
  Town.Jobs = Growing();
  Town.Projects = {Workshop()};
  std::vector<uint8_t> Wire;
  CommandCodec::Encode(QueuedCommand{1, 2, 0, Town}, &Wire);
  size_t Offset = 0;
  const std::optional<QueuedCommand> Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  const auto& City = std::get<SpawnCityCommand>(Got->Command);
  CHECK_EQ(City.Jobs.PerHundred, 20);
  REQUIRE_EQ(City.Projects.size(), 1u);
  CHECK(City.Projects[0] == Workshop());
}

// ------------------------------------------------------- source and use

TEST_CASE("Construction - a catalogue is held to every good being made by a "
          "job and used by something, naming the first that isn't") {
  std::string Why;
  // nothing makes or uses anything
  const std::optional<EntityCatalogue> Idle = CatalogueWith("", &Why);
  REQUIRE_MESSAGE(Idle.has_value(), Why);
  CHECK_FALSE(EveryGoodMadeAndUsed(*Idle, &Why));
  CHECK_EQ(Why, "wood is made by no job");

  // a job makes every good, but nothing uses armour
  std::string Makes;
  std::string Uses;
  const std::vector<ResourceSpec> Goods = TestGoods();
  for (std::size_t r = 0; r < Goods.size(); ++r) {
    Makes += (r ? ", \"" : "\"") + Goods[r].Key + "\": 1";
    if (Goods[r].Key != "armour") {
      Uses += (Uses.empty() ? "\"" : ", \"") + Goods[r].Key + "\": 1";
    }
  }
  const std::string Jobs =
      R"(, "jobs": { "slots": 1, "rings": 0, "list": [ { "name": "all",
      "label": "ALL", "class": "unskilled", "fixed": 1, "per_minute": { )" +
      Makes + " }, \"inputs\": { " + Uses + " } } ] }";
  const std::optional<EntityCatalogue> Unused = CatalogueWith(Jobs, &Why);
  REQUIRE_MESSAGE(Unused.has_value(), Why);
  CHECK_FALSE(EveryGoodMadeAndUsed(*Unused, &Why));
  CHECK_EQ(Why, "armour is used by nothing");

  // and a project's materials count as a use
  const std::optional<EntityCatalogue> Used = CatalogueWith(
      Jobs + R"(, "projects": [ { "name": "h", "label": "H", "seconds": 1,
      "capacity": 1, "materials": { "armour": 1 } } ])",
      &Why);
  REQUIRE_MESSAGE(Used.has_value(), Why);
  CHECK(EveryGoodMadeAndUsed(*Used, &Why));
}

TEST_CASE("Construction - the game's goods are all made and used, its city "
          "grows slots with its people and builds with stone and bones") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  CHECK(EveryGoodMadeAndUsed(*Game, &Why));
  const EntityBlueprint* City = Game->Find("city");
  REQUIRE(City != nullptr);
  CHECK_GT(City->Jobs.PerHundred, 0);
  const std::optional<std::size_t> Stone = FindResource(Game->Resources(),
                                                        "stone");
  const std::optional<std::size_t> Bones = FindResource(Game->Resources(),
                                                        "bones");
  REQUIRE(Stone.has_value());
  REQUIRE(Bones.has_value());
  REQUIRE_FALSE(City->Projects.empty());
  CHECK_GT(City->Projects[0].Materials[*Stone], 0);
  CHECK_GT(City->Projects[0].Materials[*Bones], 0);
  bool AddsSlots = false;
  for (const CityProjectSpec& Project : City->Projects) {
    AddsSlots = AddsSlots || Project.Slots > 0;
  }
  CHECK(AddsSlots);
}
