// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "DetachedRenderQueue.h"
#include "TestPlayerInbox.h"
#include "TestResources.h"
#include "core/ErrorReporter.h"
#include "input/ActionCommand.h"
#include "sim/CityBuildings.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/ECSHelper.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/Treasury.h"

// each player's money: how the simulation keeps it, what a city pays its
// owner in taxes and for the surplus it sells, what placing things and
// starting projects costs, and how a blueprint sets all of it

namespace {
constexpr auto kUnskilled = static_cast<std::size_t>(SocialClass::Unskilled);
constexpr auto kSkilled = static_cast<std::size_t>(SocialClass::Skilled);
constexpr auto kNoble = static_cast<std::size_t>(SocialClass::Noble);
constexpr int kTicksPerMinute = 1200;
constexpr int32_t kOwner = 7;

// a placed city of Unskilled heads, each paying Tax hundredths a minute
// with a job and needing Needs a minute, owned by kOwner unless Owned is
// false. Buildings unskilled jobs, if any
entt::entity City(entt::registry* Registry, int32_t Unskilled, int32_t Tax,
                  int32_t Buildings = 0, const ResourceCounts& Needs = Rates(),
                  bool Owned = true) {
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Vec3::UnitY(), Vec3::UnitY());
  if (Owned) Registry->emplace<OwnershipComponent>(Entity, kOwner);
  CityPopulationComponent People;
  People.Heads[kUnskilled] = Unskilled;
  People.Taxes[kUnskilled] = Tax;
  for (ResourceCounts& Class : People.Needs) Class = Rates();
  People.Needs[kUnskilled] = Needs;
  Registry->emplace<CityPopulationComponent>(Entity, People);
  Registry->emplace<CityStockComponent>(Entity, StartingStock(TestGoods()));
  BuildingsSpec Spec;
  if (Buildings > 0) {
    BuildingSpec Labour;
    Labour.Name = Labour.Label = "labourer";
    Labour.Levels = Buildings;
    Labour.Staff[static_cast<std::size_t>(SocialClass::Unskilled)] = 1;
    Labour.PerMinute = Labour.Inputs = Labour.Upkeep = Rates();
    Spec.Buildings = {Labour};
  }
  Registry->emplace<CityBuildingsComponent>(Entity,
                                            StartingBuildings(Spec, {}));
  return Entity;
}

void Work(entt::registry* Registry, int Ticks) {
  for (int i = 0; i < Ticks; ++i) WorkBuildings(Registry);
}

// a catalogue with TestGoods, a town costing 30 to found with a housing
// project costing 15 and a palace costing 100, and Extra before its
// blueprints, or the reason it was refused
std::optional<EntityCatalogue> Catalogue(std::string* Why,
                                         const std::string& Extra =
                                             R"("starting_money": 50, )",
                                         const std::string& Town = "") {
  return EntityCatalogue::Parse(
      R"({ "destroy_label": "DES", )" + TestGoodsJson() + Extra + R"(
    "found_without_selection": [ "town" ],
    "blueprints": [ { "name": "town", "label": "TOWN", "archetype": "city",
      "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
      "units_per_minute": 0, "cost": 30, )" +
          Town + R"("projects": [
        { "name": "housing", "label": "HOUSE", "seconds": 1, "capacity": 10,
          "cost": 15 },
        { "name": "palace", "label": "PALACE", "seconds": 1, "capacity": 1,
          "cost": 100 } ] } ] })",
      Why);
}

std::string Refusal(const std::string& Extra, const std::string& Town = "") {
  std::string Why;
  CHECK_FALSE(Catalogue(&Why, Extra, Town).has_value());
  return Why;
}

// a simulation founding towns from Catalogue, with player 1's inbox
struct TownWorld {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, {&NoRenderer.Queue, nullptr}};
  TestPlayerInbox Inbox;

  TownWorld() {
    std::string Why;
    const std::optional<EntityCatalogue> Blueprints = Catalogue(&Why);
    REQUIRE_MESSAGE(Blueprints.has_value(), Why);
    Factory.SetCatalogue(*Blueprints);
    Inbox.RegisterWith(&Factory, 1);
  }

  entt::entity Found(const Vec3& At) {
    return Factory.SpawnFromBlueprint(
        SpawnBlueprintCommand("town", "n", "e", At, At, BiomeType::Plains, 1));
  }

  void Select(const Vec3& At) {
    Factory.Apply(SelectAtCursorCommand(
        1, SimRay(At + Vec3::UnitY(), -Vec3::UnitY()), false));
    Inbox.TakeSelectionResults();
  }
};
}  // namespace

// --------------------------------------------------------------- treasury

TEST_CASE("Money - a player starts with the starting money, and reading it "
          "writes nothing down") {
  entt::registry Registry;
  CHECK_EQ(MoneyOf(Registry, 1), 0);
  SetStartingMoney(&Registry, 200);
  CHECK_EQ(MoneyOf(Registry, 1), 200);
  CHECK_EQ(MoneyOf(Registry, 2), 200);
  CHECK(Registry.ctx().get<Treasury>().Money.empty());

  AddMoney(&Registry, 1, 15);
  CHECK_EQ(MoneyOf(Registry, 1), 215);
  CHECK_EQ(MoneyOf(Registry, 2), 200);
}

TEST_CASE("Money - spending takes what a player has, and nothing more") {
  entt::registry Registry;
  SetStartingMoney(&Registry, 40);
  CHECK(Spend(&Registry, 1, 25));
  CHECK_EQ(MoneyOf(Registry, 1), 15);
  CHECK_FALSE(Spend(&Registry, 1, 16));
  CHECK_EQ(MoneyOf(Registry, 1), 15);
  CHECK(Spend(&Registry, 1, 15));
  CHECK_EQ(MoneyOf(Registry, 1), 0);
  // spending nothing is always fine, and writes nothing down
  CHECK(Spend(&Registry, 2, 0));
  CHECK_EQ(Registry.ctx().get<Treasury>().Money.count(2), 0u);
}

TEST_CASE("Money - the state hash sees every player's money, but not a "
          "read of it") {
  entt::registry A;
  entt::registry B;
  SetStartingMoney(&A, 10);
  SetStartingMoney(&B, 10);
  CHECK_EQ(HashSimulation(A), HashSimulation(B));
  MoneyOf(B, 3);
  CHECK_EQ(HashSimulation(A), HashSimulation(B));
  AddMoney(&B, 3, 1);
  CHECK_NE(HashSimulation(A), HashSimulation(B));
  AddMoney(&A, 3, 1);
  CHECK_EQ(HashSimulation(A), HashSimulation(B));
}

// ----------------------------------------------------------------- income

TEST_CASE("Money - a city pays its owner its employed heads' taxes, a coin "
          "at a time") {
  entt::registry Registry;
  // 3 heads paying a coin a minute each, 2 of them with jobs
  const entt::entity Town = City(&Registry, 3, 100, 2);
  Work(&Registry, kTicksPerMinute - 1);
  CHECK_EQ(MoneyOf(Registry, kOwner), 1);
  Work(&Registry, 1);
  CHECK_EQ(MoneyOf(Registry, kOwner), 2);
  CHECK_EQ(Registry.get<CityStockComponent>(Town).Taxes, 200);
}

TEST_CASE("Money - heads short of their needs pay as much of their taxes as "
          "their needs are met") {
  entt::registry Registry;
  // 2 employed heads eating a meat a minute each, with a meat for half a
  // minute: their first half minute's taxes only
  const entt::entity Town =
      City(&Registry, 2, 100, 2, Rates({{kMeat, 100}}));
  Registry.get<CityStockComponent>(Town).Stock[kMeat] = 1;
  Work(&Registry, kTicksPerMinute);
  CHECK_EQ(MoneyOf(Registry, kOwner), 1);
  CHECK_EQ(Registry.get<CityStockComponent>(Town).Taxes, 0);
}

TEST_CASE("Money - a city sells what it keeps beyond ten minutes of what it "
          "wants, at its own price") {
  entt::registry Registry;
  const entt::entity Town = City(&Registry, 2, 0, 0, Rates({{kStone, 50}}));
  CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  // a stone a minute wanted keeps 10, and 30 kept is 3 a minute offered
  // against 1 wanted: a third of stone's base of 10, rounded down
  Stock.Stock[kStone] = 30;
  // nothing wants fur: all of it goes, at a quarter of its base
  Stock.Stock[kFur] = 4;
  Work(&Registry, 1);
  CHECK_EQ(Stock.Stock[kStone], 10);
  CHECK_EQ(Stock.Stock[kFur], 0);
  CHECK_EQ(MoneyOf(Registry, kOwner), 20 * 3 + 4 * 5);

  // nothing more to sell
  Work(&Registry, 1);
  CHECK_EQ(MoneyOf(Registry, kOwner), 80);
}

TEST_CASE("Money - a city with no owner pays and sells nothing") {
  entt::registry Registry;
  const entt::entity Town = City(&Registry, 2, 100, 2, Rates(), false);
  Registry.get<CityStockComponent>(Town).Stock[kStone] = 30;
  Work(&Registry, kTicksPerMinute);
  CHECK_EQ(Registry.get<CityStockComponent>(Town).Stock[kStone], 30);
  CHECK_FALSE(Registry.ctx().contains<Treasury>());
}

// --------------------------------------------------------------- spending

TEST_CASE("Money - placing a blueprint costs its cost, and is refused when "
          "the player can't afford it") {
  TownWorld World;
  CHECK_EQ(MoneyOf(World.Registry, 1), 50);
  const bool First = World.Found(Vec3(0.f, 1.f, 0.f)) != entt::null;
  CHECK(First);
  CHECK_EQ(MoneyOf(World.Registry, 1), 20);
  const bool Second = World.Found(Vec3(1.f, 0.f, 0.f)) != entt::null;
  CHECK_FALSE(Second);
  CHECK_EQ(MoneyOf(World.Registry, 1), 20);
  CHECK_EQ(World.Registry.view<CityStockComponent>().size(), 1u);
}

TEST_CASE("Money - starting a project costs its cost, and one the player "
          "can't afford isn't started") {
  TownWorld World;
  const Vec3 At(0.f, 1.f, 0.f);
  const entt::entity Town = World.Found(At);
  const bool Placed = Town != entt::null;
  REQUIRE(Placed);
  World.Select(At);
  const auto& Projects = World.Registry.get<CityProjectsComponent>(Town);

  World.Factory.Apply(StartCityProjectCommand(1, "palace"));
  CHECK_EQ(Projects.Active, -1);
  CHECK_EQ(MoneyOf(World.Registry, 1), 20);

  World.Factory.Apply(StartCityProjectCommand(1, "housing"));
  CHECK_EQ(Projects.Active, 0);
  CHECK_EQ(MoneyOf(World.Registry, 1), 5);
  // one at a time, and nothing charged for one that can't start
  AddMoney(&World.Registry, 1, 100);
  World.Factory.Apply(StartCityProjectCommand(1, "housing"));
  CHECK_EQ(MoneyOf(World.Registry, 1), 105);
  World.Factory.Apply(StartCityProjectCommand(1, "nothing"));
  CHECK_EQ(MoneyOf(World.Registry, 1), 105);
}

TEST_CASE("Money - the player is sent their money, again only once it "
          "changes") {
  TownWorld World;
  World.Factory.SendMoney();
  CHECK_EQ(World.Inbox.TakeMoney(), std::vector<int64_t>{50});
  World.Factory.SendMoney();
  CHECK(World.Inbox.TakeMoney().empty());
  World.Found(Vec3(0.f, 1.f, 0.f));
  World.Factory.SendMoney();
  CHECK_EQ(World.Inbox.TakeMoney(), std::vector<int64_t>{20});
}

TEST_CASE("Money - the wheel is told what each blueprint costs") {
  TownWorld World;
  const std::vector<WheelOption> Options = World.Factory.WheelOptionsFor(1);
  REQUIRE_EQ(Options.size(), 1u);
  CHECK_EQ(Options[0].Cost, 30);
}

// ----------------------------------------------------------- the blueprint

TEST_CASE("Money - a blueprint's money is read, and none without it") {
  std::string Why;
  const std::optional<EntityCatalogue> Read = Catalogue(
      &Why, R"("starting_money": 50, )",
      R"("population": { "start": 1, "seconds_per_person": 1,
        "mix": { "unskilled": 100 },
        "taxes": { "unskilled": 0.5, "noble": 2 } }, )");
  REQUIRE_MESSAGE(Read.has_value(), Why);
  CHECK_EQ(Read->StartingMoney(), 50);
  const EntityBlueprint* Town = Read->Find("town");
  CHECK_EQ(Town->Cost, 30);
  CHECK_EQ(Town->Projects[0].Cost, 15);
  CHECK_EQ(Town->Population.Taxes[kUnskilled], 50);
  CHECK_EQ(Town->Population.Taxes[kNoble], 200);

  const std::optional<EntityCatalogue> Free = EntityCatalogue::Parse(
      R"({ "destroy_label": "DES", "blueprints": [] })", &Why);
  REQUIRE_MESSAGE(Free.has_value(), Why);
  CHECK_EQ(Free->StartingMoney(), 0);
}

TEST_CASE("Money - a blueprint's money is refused when it can't be counted") {
  const auto Says = [](const std::string& Why, const char* Part) {
    const bool Found = Why.find(Part) != std::string::npos;
    if (!Found) MESSAGE(Why);
    return Found;
  };
  CHECK(Says(Refusal(R"("starting_money": -1, )"), "starting_money"));
  CHECK(Says(Refusal(R"("starting_money": "lots", )"), "wrong type"));
  CHECK(Says(Refusal(R"("starting_money": 1000000000001, )"),
             "0 to 1000000000000"));
  CHECK(Says(Refusal("", R"("population": { "start": 1,
      "seconds_per_person": 1, "mix": { "unskilled": 100 },
      "taxes": { "serf": 1 } }, )"),
             "serf"));
  CHECK(Says(Refusal("", R"("population": { "start": 1,
      "seconds_per_person": 1, "mix": { "unskilled": 100 },
      "taxes": { "noble": -1 } }, )"),
             "out of range"));
  // the town's own cost, made negative
  std::string Why;
  std::string Json = R"({ "destroy_label": "DES", "blueprints": [
    { "name": "town", "label": "TOWN", "archetype": "city",
      "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
      "units_per_minute": 0, "cost": -5 } ] })";
  CHECK_FALSE(EntityCatalogue::Parse(Json, &Why).has_value());
  CHECK(Says(Why, "cost"));
  Json = R"({ "destroy_label": "DES", "blueprints": [
    { "name": "town", "label": "TOWN", "archetype": "city",
      "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
      "units_per_minute": 0, "projects": [ { "name": "h", "label": "H",
        "seconds": 1, "capacity": 1, "cost": -1 } ] } ] })";
  CHECK_FALSE(EntityCatalogue::Parse(Json, &Why).has_value());
  CHECK(Says(Why, "cost"));
}

TEST_CASE("Money - the game's players start able to afford a unit, its "
          "working classes pay taxes, and housing costs something") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const EntityBlueprint* City = Game->Find("city");
  const EntityBlueprint* Unit = Game->Find("unit");
  REQUIRE(City != nullptr);
  REQUIRE(Unit != nullptr);
  CHECK_GT(Unit->Cost, 0);
  CHECK_LE(Unit->Cost, Game->StartingMoney());
  CHECK_EQ(City->Cost, 0);
  CHECK_GT(City->Population.Taxes[kUnskilled], 0);
  CHECK_GT(City->Population.Taxes[kSkilled], 0);
  REQUIRE_FALSE(City->Projects.empty());
  CHECK_GT(City->Projects[0].Cost, 0);
}
