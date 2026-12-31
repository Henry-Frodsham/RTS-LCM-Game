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
#include "engine/core/ErrorReporter.h"
#include "engine/input/InputCommand.h"
#include "sim/CityBuildings.h"
#include "sim/CityComponents.h"
#include "sim/CityHousing.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/ECSHelper.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/Treasury.h"

// who owns a city's buildings: the state at founding, and whoever funds a
// new level, each paid the building's profits by what they paid in

namespace {
constexpr auto kPeasants = static_cast<std::size_t>(SocialClass::Peasants);
constexpr auto kNoble = static_cast<std::size_t>(SocialClass::Noble);
constexpr auto kForest = static_cast<std::size_t>(BiomeType::Forest);

// a mill of Levels levels costing 100 and 5 points a level, and a lumber
// camp of up to 2 levels a forest tile, starting at half
BuildingsSpec Spec(int32_t Levels = 2) {
  BuildingSpec Mill;
  Mill.Name = Mill.Label = "mill";
  Mill.Staff[kPeasants] = 1;
  Mill.Levels = Levels;
  Mill.Cost = 100;
  Mill.Points = 5;
  Mill.PerMinute = Rates({{kStone, 100}});
  Mill.Inputs = Mill.Upkeep = Rates();
  BuildingSpec Camp = Mill;
  Camp.Name = Camp.Label = "camp";
  Camp.Levels = 0;
  Camp.Land[kForest] = 200;
  BuildingsSpec Out;
  Out.Buildings = {Mill, Camp};
  return Out;
}

BiomeCounts Forest(int32_t Tiles) {
  BiomeCounts Land{};
  Land[kForest] = Tiles;
  return Land;
}

// what each holder paid into Owners, the state's first
std::vector<int64_t> Paid(const std::vector<Stake>& Owners) {
  std::vector<int64_t> Out;
  for (const Stake& Each : Owners) Out.push_back(Each.Paid);
  return Out;
}

// a catalogue with TestGoods and a town with a mill, as Spec(), for player
// 1 with 250 to spend
std::optional<EntityCatalogue> Catalogue(std::string* Why) {
  return EntityCatalogue::Parse(
      R"({ "destroy_label": "DES", "starting_money": 250, )" +
          TestGoodsJson() + R"(
    "found_without_selection": [ "town" ],
    "blueprints": [ { "name": "town", "label": "TOWN", "archetype": "city",
      "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
      "units_per_minute": 0, "population": { "start": 10,
      "seconds_per_person": 10, "mix": { "peasants": 100 } },
      "buildings": { "rings": 0, "list": [ { "name": "mill",
        "label": "Mill", "staff": { "peasants": 1 }, "levels": 2,
        "cost": 100, "points": 5, "per_minute": { "stone": 1 } } ] } } ] })",
      Why);
}

// a simulation founding mill towns, with no globe
struct TownWorld {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  TestPlayerInbox Inbox;

  TownWorld() {
    std::string Why;
    const std::optional<EntityCatalogue> Blueprints = Catalogue(&Why);
    REQUIRE_MESSAGE(Blueprints.has_value(), Why);
    Factory.SetCatalogue(*Blueprints);
    Inbox.RegisterWith(&Factory, 1);
  }

  // founded for Player, and on player 1's tab
  entt::entity Found(int Player = 1) {
    SpawnBlueprintCommand Town("town", "n", "e", Vec3(0.f, 1.f, 0.f),
                               Vec3::UnitY(), BiomeType::Plains, Player);
    const entt::entity Entity = Factory.SpawnFromBlueprint(Town);
    const bool Placed = Entity != entt::null;
    REQUIRE(Placed);
    NoRenderer.Queue.Dispatch();
    Factory.Apply(SelectAtCursorCommand(
        1, SimRay(Vec3(0.f, 2.f, 0.f), -Vec3::UnitY()), false));
    Inbox.TakeSelectionResults();
    return Entity;
  }

  CityBuildingsComponent& Buildings(entt::entity Town) {
    return Registry.get<CityBuildingsComponent>(Town);
  }
};
}  // namespace

// ------------------------------------------------------------- ownership

TEST_CASE("Investment - the state owns a city's buildings at founding, by "
          "what their levels cost, and a project's levels are its too") {
  CityBuildingsComponent City = StartingBuildings(Spec(), Forest(2));
  REQUIRE_EQ(City.Owners.size(), 2u);
  REQUIRE_EQ(City.Owners[0].size(), 1u);
  CHECK(City.Owners[0][0].IsState());
  CHECK_EQ(City.Owners[0][0].Paid, 200);
  CHECK_EQ(City.Owners[1][0].Paid, 200);
  CHECK_EQ(AddLevels(&City, "mill", 3), 3);
  CHECK_EQ(Paid(City.Owners[0]), std::vector<int64_t>{500});
}

TEST_CASE("Investment - a funded level is queued while there is room for "
          "it, counting those queued already") {
  CityBuildingsComponent City = StartingBuildings(Spec(), Forest(2));
  // the camp's cap is 4, and it starts at 2
  const Stake Noble{static_cast<entt::entity>(7), 2, 100};
  CHECK(FundLevel(&City, 1, Noble));
  CHECK(FundLevel(&City, 1, Stake{entt::null, 0, 100}));
  CHECK_FALSE(FundLevel(&City, 1, Noble));
  CHECK_EQ(City.Queue.size(), 2u);
  CHECK_EQ(City.Queue[0].Building, 1);
  CHECK_FALSE(FundLevel(&City, 2, Noble));
  CHECK_EQ(City.Levels[1], 2);
}

TEST_CASE("Investment - a queued level is built from construction once no "
          "project is under way, and its funder owns a share") {
  entt::registry Registry;
  const entt::entity Town = Registry.create();
  auto& City = Registry.emplace<CityBuildingsComponent>(
      Town, StartingBuildings(Spec(), Forest(2)));
  auto& Projects = Registry.emplace<CityProjectsComponent>(Town);
  Projects.Available = {{"hall", "HALL", 1, 0}};
  const Stake Noble{Town, static_cast<int32_t>(kNoble), 100};
  REQUIRE(FundLevel(&City, 0, Noble));

  // a project comes first
  REQUIRE(Projects.Start("hall"));
  City.Built = 3 * kWorkPerUnit;
  AdvanceCityProjects(&Registry);
  CHECK_EQ(Projects.Active, -1);
  CHECK_EQ(City.QueueDone, 0);

  for (int i = 0; i < 4; ++i) {
    City.Built = kWorkPerUnit;
    AdvanceCityProjects(&Registry);
  }
  CHECK_EQ(City.Levels[0], 2);
  City.Built = kWorkPerUnit;
  AdvanceCityProjects(&Registry);
  CHECK_EQ(City.Levels[0], 3);
  CHECK(City.Queue.empty());
  CHECK_EQ(Paid(City.Owners[0]), std::vector<int64_t>{200, 100});
  CHECK_EQ(City.Owners[0][1].City, Town);
}

TEST_CASE("Investment - builders work while a level is queued") {
  CityBuildingsComponent City = StartingBuildings(Spec(), Forest(2));
  City.Buildings[0].Construction = 100;
  City.Constructing = false;
  FillBuildings(&City, ClassCounts{5});
  CHECK_EQ(City.Filled[0], 0);
  City.Constructing = true;
  FillBuildings(&City, ClassCounts{5});
  CHECK_EQ(City.Filled[0], 2);
}

// ---------------------------------------------------------------- profits

TEST_CASE("Investment - a building's profit is paid out by what each owner "
          "paid, and a loss taken from savings no lower than none") {
  entt::registry Registry;
  const entt::entity Town = Registry.create();
  auto& People = Registry.emplace<CityPopulationComponent>(Town);
  const std::vector<Stake> Owners = {
      {entt::null, 0, 200}, {Town, static_cast<int32_t>(kNoble), 100}};
  // a third to the nobles, the rest to the state
  CHECK_EQ(PayOwners(&Registry, Owners, 900), 600);
  CHECK_EQ(People.Savings[kNoble], 300);
  // rounding is the state's
  CHECK_EQ(PayOwners(&Registry, Owners, 10), 7);
  CHECK_EQ(People.Savings[kNoble], 303);
  CHECK_EQ(PayOwners(&Registry, Owners, -3000), -2000);
  CHECK_EQ(People.Savings[kNoble], 0);
  // with nothing paid in, all of it is the state's
  CHECK_EQ(PayOwners(&Registry, {{entt::null, 0, 0}}, 50), 50);
  // and a holder whose city is gone is passed over
  const std::vector<Stake> Gone = {{entt::null, 0, 100},
                                   {static_cast<entt::entity>(99), 2, 100}};
  CHECK_EQ(PayOwners(&Registry, Gone, 100), 100);
}

TEST_CASE("Investment - the dividends of a city's own classes are tallied") {
  entt::registry Registry;
  const entt::entity Town = Registry.create();
  const entt::entity Other = Registry.create();
  Registry.emplace<CityPopulationComponent>(Town);
  Registry.emplace<CityPopulationComponent>(Other);
  std::array<int64_t, kSocialClassCount> Dividends{};
  const std::vector<Stake> Owners = {
      {Town, static_cast<int32_t>(kNoble), 100},
      {Other, static_cast<int32_t>(kNoble), 100}};
  PayOwners(&Registry, Owners, 1000, Town, &Dividends);
  CHECK_EQ(Dividends[kNoble], 500);
  PayOwners(&Registry, Owners, -200, Town, &Dividends);
  CHECK_EQ(Dividends[kNoble], 400);
}

TEST_CASE("Investment - a city's work pays its buildings' private owners "
          "their share of the profit") {
  entt::registry Registry;
  const entt::entity Town = Registry.create();
  Registry.emplace<TransformComponent>(Town, Vec3::UnitY(), Vec3::UnitY());
  Registry.emplace<OwnershipComponent>(Town, 1);
  CityPopulationComponent People;
  People.Heads[kPeasants] = 2;
  Registry.emplace<CityPopulationComponent>(Town, People);
  Registry.emplace<CityStockComponent>(Town, StartingStock(TestGoods()));
  CityBuildingsComponent City = StartingBuildings(Spec(), Forest(0));
  // the nobles own half the mill, and so half the 2000 its 2 millers' stone
  // at 10 earns in a tick
  City.Owners[0].push_back({Town, static_cast<int32_t>(kNoble), 200});
  Registry.emplace<CityBuildingsComponent>(Town, City);
  WorkBuildings(&Registry);
  CHECK_EQ(Registry.get<CityPopulationComponent>(Town).Savings[kNoble], 1000);
  CHECK_EQ(Registry.get<CityStockComponent>(Town).Earning, 1000);
}

// ------------------------------------------------------------------- pool

namespace {
constexpr auto kWealthy = static_cast<std::size_t>(SocialClass::Wealthy);
constexpr int32_t kTicksPerMinute = 1200;

// a city of Spec() with both buildings worth Worth a worker, its pool
// empty, nobles and wealthy who invest Percent a minute, and more
// peasants than it has places for
struct Investors {
  CityBuildingsComponent City = StartingBuildings(Spec(), Forest(2));
  CityPopulationComponent People;
  explicit Investors(int64_t Worth = 1000, int32_t Percent = 10) {
    City.Worth = {Worth, Worth};
    People.Invests[kNoble] = People.Invests[kWealthy] = Percent;
    People.Heads[kPeasants] = 10;
    // its buildings full, as only a full one is worth another level
    FillBuildings(&City, People.Heads);
  }
  InvestingCity As(entt::entity Entity = entt::null) {
    return {Entity, &City, &People};
  }
  void Invest(int32_t Ticks, entt::entity Entity = entt::null) {
    InvestSavings({As(Entity)}, Ticks);
  }
};

// a city of Player's (or no one's, for -1) in Registry, as Investors(Worth)
// with Nobles coins in its nobles' pool
entt::entity PoolCity(entt::registry* Registry, int32_t Player, int64_t Worth,
                      int64_t Nobles) {
  const entt::entity Entity = Registry->create();
  if (Player >= 0) Registry->emplace<OwnershipComponent>(Entity, Player);
  Investors Town(Worth);
  Town.City.Pool[kNoble] = Nobles * kMoneyPerCoin;
  Registry->emplace<CityBuildingsComponent>(Entity, Town.City);
  Registry->emplace<CityPopulationComponent>(Entity, Town.People);
  Registry->emplace<CityStockComponent>(Entity, StartingStock(TestGoods()));
  return Entity;
}
}  // namespace

TEST_CASE("Investment - the best investment earns most over its cost, with "
          "room for a level, and none earns nothing") {
  Investors Town;
  Town.City.Worth = {1000, 2000};
  CHECK_EQ(BestInvestment(Town.City, ClassCounts{}, Town.People.Heads), 1);
  // dearer, it earns less for what it costs
  Town.City.Buildings[1].Cost = 300;
  CHECK_EQ(BestInvestment(Town.City, ClassCounts{}, Town.People.Heads), 0);
  // the mill is full
  Town.City.MaxLevels[0] = Town.City.Levels[0];
  CHECK_EQ(BestInvestment(Town.City, ClassCounts{}, Town.People.Heads), 1);
  // the camp full, counting a queued level
  Town.City.Levels[1] = Town.City.MaxLevels[1] - 1;
  REQUIRE(FundLevel(&Town.City, 1, Stake{}));
  CHECK_EQ(BestInvestment(Town.City, ClassCounts{}, Town.People.Heads), -1);
}

TEST_CASE("Investment - a building making a good the city is short of earns "
          "a bonus towards being the best investment") {
  Investors Town;
  Town.City.Worth = {1000, 1400};
  // the camp earns more while nothing is short
  Town.City.Buildings[0].PerMinute = Rates({{kWood, 100}});
  CityStockComponent Stock = StartingStock(TestGoods());
  CHECK_EQ(
      BestInvestment(Town.City, ClassCounts{}, Town.People.Heads, &Stock), 1);
  // short of the mill's wood, it earns half as much again
  Stock.Demand[kWood] = 10;
  Stock.Supply[kWood] = 5;
  CHECK_EQ(
      BestInvestment(Town.City, ClassCounts{}, Town.People.Heads, &Stock), 0);
  // and no bonus makes a loss a gain
  ClassCounts Wages{};
  Wages[kPeasants] = 1200;
  CHECK_EQ(BestInvestment(Town.City, Wages, Town.People.Heads, &Stock), 1);
}

TEST_CASE("Investment - a building whose wages eat its worth, or that costs "
          "nothing, is no investment") {
  Investors Town;
  ClassCounts Wages{};
  Wages[kPeasants] = 1000;
  CHECK_EQ(BestInvestment(Town.City, Wages, Town.People.Heads), -1);
  Town.City.Buildings[0].Cost = Town.City.Buildings[1].Cost = 0;
  CHECK_EQ(BestInvestment(Town.City, ClassCounts{}, Town.People.Heads), -1);
}

TEST_CASE("Investment - classes put their invests percent of their savings "
          "into the pool a minute, and none past what they have") {
  Investors Town;
  Town.People.Savings[kNoble] = 1000 * kMoneyPerCoin;
  Town.People.Savings[kPeasants] = 1000 * kMoneyPerCoin;
  for (int i = 0; i < 60; ++i) {
    Town.Invest(kTicksPerMinute / 60);
  }
  // a tenth a minute of what is left each second, so a little under 100
  CHECK_GT(Town.City.Pool[kNoble], 95 * kMoneyPerCoin);
  CHECK_LT(Town.City.Pool[kNoble], 100 * kMoneyPerCoin);
  CHECK_EQ(Town.City.Pool[kNoble] + Town.People.Savings[kNoble],
           1000 * kMoneyPerCoin);
  CHECK_EQ(Town.City.Pool[kPeasants], 0);
  // not yet the 100 a level costs
  CHECK(Town.City.Queue.empty());

  Town.People.Savings[kWealthy] = -50;
  Town.Invest(kTicksPerMinute);
  CHECK_EQ(Town.City.Pool[kWealthy], 0);
  CHECK_EQ(Town.People.Savings[kWealthy], -50);
}

TEST_CASE("Investment - nothing is put by while no level would earn, none "
          "has hands to staff it, or one is queued") {
  Investors Town(0);
  Town.People.Savings[kNoble] = 1000 * kMoneyPerCoin;
  Town.Invest(kTicksPerMinute);
  CHECK_EQ(Town.City.Pool[kNoble], 0);
  // worth something, but every peasants head has a place
  Town.City.Worth = {1000, 1000};
  Town.People.Heads[kPeasants] = 4;
  Town.Invest(kTicksPerMinute);
  CHECK_EQ(Town.City.Pool[kNoble], 0);
  // with hands for it, but a level already queued
  Town.People.Heads[kPeasants] = 10;
  REQUIRE(FundLevel(&Town.City, 0, Stake{}));
  Town.Invest(kTicksPerMinute);
  CHECK_EQ(Town.City.Pool[kNoble], 0);
  CHECK_EQ(Town.People.Savings[kNoble], 1000 * kMoneyPerCoin);
}

TEST_CASE("Investment - a level is an investment only while the heads no "
          "place would employ can staff it, counting queued levels' places") {
  Investors Town;
  Town.City.Worth = {1000, 2000};
  // 4 places, so 2 of 6 heads are without one: enough for a level of 1
  Town.People.Heads[kPeasants] = 6;
  CHECK_EQ(Unplaced(Town.City, Town.People.Heads)[kPeasants], 2);
  CHECK_EQ(BestInvestment(Town.City, ClassCounts{}, Town.People.Heads), 1);
  REQUIRE(FundLevel(&Town.City, 1, Stake{}));
  REQUIRE(FundLevel(&Town.City, 0, Stake{}));
  CHECK_EQ(Unplaced(Town.City, Town.People.Heads)[kPeasants], 0);
  CHECK_EQ(BestInvestment(Town.City, ClassCounts{}, Town.People.Heads), -1);
  // a camp wanting two to a level: its 2 levels and the queued one take 6
  Town.City.Queue.pop_back();
  Town.City.Buildings[1].Staff[kPeasants] = 2;
  CHECK_EQ(Unplaced(Town.City, Town.People.Heads)[kPeasants], 0);
  Town.People.Heads[kPeasants] = 9;
  CHECK_EQ(Unplaced(Town.City, Town.People.Heads)[kPeasants], 1);
  CHECK_EQ(BestInvestment(Town.City, ClassCounts{}, Town.People.Heads), 0);
  Town.People.Heads[kPeasants] = 10;
  FillBuildings(&Town.City, Town.People.Heads);
  CHECK_EQ(BestInvestment(Town.City, ClassCounts{}, Town.People.Heads), 1);
}

TEST_CASE("Investment - a building standing part empty is no investment, "
          "nor one that hires less than all its places") {
  Investors Town;
  Town.City.Worth = {1000, 2000};
  REQUIRE_EQ(BestInvestment(Town.City, ClassCounts{}, Town.People.Heads), 1);
  // the camp a head short
  --Town.City.Filled[1];
  CHECK_EQ(BestInvestment(Town.City, ClassCounts{}, Town.People.Heads), 0);
  // full again, but hiring half its places, as it does after its work has
  // paid too little
  Town.City.Staffing[1] = 50;
  FillBuildings(&Town.City, Town.People.Heads);
  CHECK_EQ(BestInvestment(Town.City, ClassCounts{}, Town.People.Heads), 0);
  Town.City.Staffing[1] = 100;
  FillBuildings(&Town.City, Town.People.Heads);
  CHECK_EQ(BestInvestment(Town.City, ClassCounts{}, Town.People.Heads), 1);
}

TEST_CASE("Investment - a level the state opens is invested in even where "
          "the building stands part empty, and is used up when it is") {
  Investors Town;
  Town.City.Worth = {1000, 2000};
  --Town.City.Filled[1];
  REQUIRE_EQ(BestInvestment(Town.City, ClassCounts{}, Town.People.Heads), 0);
  // the camp has room for 2 more, counting what is opened
  CHECK(OpenLevel(&Town.City, 1));
  CHECK_EQ(BestInvestment(Town.City, ClassCounts{}, Town.People.Heads), 1);
  Town.City.Pool[kNoble] = 100 * kMoneyPerCoin;
  Town.Invest(1, static_cast<entt::entity>(3));
  REQUIRE_EQ(Town.City.Queue.size(), 1u);
  CHECK_EQ(Town.City.Queue[0].Building, 1);
  CHECK(Town.City.Open.empty());
}

TEST_CASE("Investment - a level can be opened only while there is room for "
          "it, counting those queued and opened already") {
  CityBuildingsComponent City = StartingBuildings(Spec(), Forest(2));
  // the camp's cap is 4, and it starts at 2
  CHECK(OpenLevel(&City, 1));
  CHECK(FundLevel(&City, 1, Stake{entt::null, 0, 100}));
  CHECK_FALSE(OpenLevel(&City, 1));
  CHECK_FALSE(OpenLevel(&City, 7));
  CHECK_EQ(City.Open.size(), 1u);
}

TEST_CASE("Investment - opening a level to investors costs the player "
          "nothing and queues nothing until they fund it") {
  TownWorld World;
  const entt::entity Town = World.Found();
  World.Factory.Apply(FundBuildingCommand(1, "mill", true));
  CHECK_EQ(MoneyOf(World.Registry, 1), 250);
  CHECK(World.Buildings(Town).Queue.empty());
  CHECK_EQ(World.Buildings(Town).Open.size(), 1u);
  World.Factory.Apply(FundBuildingCommand(1, "castle", true));
  CHECK_EQ(World.Buildings(Town).Open.size(), 1u);
}

TEST_CASE("Investment - once the pool holds a level's cost, it funds the "
          "best investment, its classes owning it by what each put in") {
  Investors Town;
  Town.City.Worth = {1000, 2000};
  Town.City.Pool[kNoble] = 75 * kMoneyPerCoin;
  Town.City.Pool[kWealthy] = 24 * kMoneyPerCoin;
  const entt::entity City = static_cast<entt::entity>(3);
  Town.Invest(1, City);
  CHECK(Town.City.Queue.empty());
  Town.City.Pool[kWealthy] += kMoneyPerCoin;
  Town.Invest(1, City);
  REQUIRE_EQ(Town.City.Queue.size(), 1u);
  CHECK_EQ(Town.City.Queue[0].Building, 1);
  const std::vector<Stake> Funders = Town.City.Queue[0].Funders;
  REQUIRE_EQ(Funders.size(), 2u);
  CHECK_EQ(Funders[0].Class, static_cast<int32_t>(kNoble));
  CHECK_EQ(Funders[0].Paid, 75);
  CHECK_EQ(Funders[1].Paid, 25);
  CHECK_EQ(Funders[1].City, City);
  CHECK_EQ(Town.City.Pool[kNoble] + Town.City.Pool[kWealthy], 0);
  // nothing more until that level is built
  Town.City.Pool[kNoble] = 500 * kMoneyPerCoin;
  Town.Invest(1, City);
  CHECK_EQ(Town.City.Queue.size(), 1u);
}

TEST_CASE("Investment - one pool for a player's cities funds the level "
          "that earns most in any of them, each city's classes owning it by "
          "what each put in") {
  Investors Low;
  Investors High(3000);
  Low.City.Pool[kNoble] = 60 * kMoneyPerCoin;
  High.City.Pool[kWealthy] = 40 * kMoneyPerCoin;
  const entt::entity LowCity = static_cast<entt::entity>(3);
  const entt::entity HighCity = static_cast<entt::entity>(4);
  InvestSavings({Low.As(LowCity), High.As(HighCity)}, 1);
  CHECK(Low.City.Queue.empty());
  REQUIRE_EQ(High.City.Queue.size(), 1u);
  const std::vector<Stake>& Funders = High.City.Queue[0].Funders;
  REQUIRE_EQ(Funders.size(), 2u);
  CHECK_EQ(Funders[0], Stake{LowCity, static_cast<int32_t>(kNoble), 60});
  CHECK_EQ(Funders[1], Stake{HighCity, static_cast<int32_t>(kWealthy), 40});
  CHECK_EQ(Low.City.Pool[kNoble] + High.City.Pool[kWealthy], 0);
}

TEST_CASE("Investment - on a tie the first city's level is funded, and a "
          "city with a level queued is passed over") {
  Investors First;
  Investors Second;
  First.City.Pool[kNoble] = 100 * kMoneyPerCoin;
  InvestSavings({First.As(), Second.As()}, 1);
  CHECK_EQ(First.City.Queue.size(), 1u);
  CHECK(Second.City.Queue.empty());
  // the first has its level queued: the second's is next, though it earns
  // less, the first's nobles paying for it
  Second.City.Worth = {500, 500};
  First.City.Pool[kNoble] = 100 * kMoneyPerCoin;
  InvestSavings({First.As(), Second.As()}, 1);
  CHECK_EQ(First.City.Queue.size(), 1u);
  CHECK_EQ(Second.City.Queue.size(), 1u);
  // both queued: nothing is put by
  First.People.Savings[kNoble] = 1000 * kMoneyPerCoin;
  InvestSavings({First.As(), Second.As()}, kTicksPerMinute);
  CHECK_EQ(First.People.Savings[kNoble], 1000 * kMoneyPerCoin);
}

TEST_CASE("Investment - each player's cities invest together, apart from "
          "other players', a city with no owner alone, and only when the "
          "pool's first city is due") {
  entt::registry Registry;
  // the first of player 1's cities has nothing worth a level, the second
  // has; player 2's and the ownerless city have money but nothing worth it
  const entt::entity Saver = PoolCity(&Registry, 1, 0, 100);
  const entt::entity Earner = PoolCity(&Registry, 1, 1000, 0);
  const entt::entity Theirs = PoolCity(&Registry, 2, 0, 100);
  const entt::entity Nobodys = PoolCity(&Registry, -1, 0, 100);
  const entt::entity Wanting = PoolCity(&Registry, -1, 1000, 0);
  const auto Queue = [&Registry](entt::entity City) {
    return Registry.get<CityBuildingsComponent>(City).Queue.size();
  };
  // neither of player 1's cities due
  const std::vector<entt::entity> NotYet{Theirs, Nobodys};
  InvestPools(&Registry, &NotYet);
  CHECK_EQ(Queue(Earner), 0u);
  InvestPools(&Registry);
  REQUIRE_EQ(Queue(Earner), 1u);
  CHECK_EQ(Registry.get<CityBuildingsComponent>(Earner).Queue[0].Funders,
           std::vector<Stake>{{Saver, static_cast<int32_t>(kNoble), 100}});
  CHECK_EQ(Queue(Saver), 0u);
  CHECK_EQ(Queue(Theirs), 0u);
  CHECK_EQ(Queue(Nobodys), 0u);
  CHECK_EQ(Queue(Wanting), 0u);
  CHECK_EQ(Registry.get<CityBuildingsComponent>(Theirs).Pool[kNoble],
           100 * kMoneyPerCoin);
}

TEST_CASE("Investment - a population's invests are read, and refused over "
          "100%") {
  const auto With = [](const std::string& Invests) {
    std::string Json = R"({ "destroy_label": "DES", "blueprints": [
      { "name": "town", "label": "TOWN", "archetype": "city",
        "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
        "units_per_minute": 0, "population": { "start": 10,
        "seconds_per_person": 10, "mix": { "peasants": 100 },
        "invests": )" + Invests + " } } ] }";
    std::string Why;
    const std::optional<EntityCatalogue> Got =
        EntityCatalogue::Parse(Json, &Why);
    return Got.has_value() ? Got->Find("town")->Population.Invests[kNoble]
                           : -1;
  };
  CHECK_EQ(With(R"({ "noble": 15 })"), 15);
  CHECK_EQ(With(R"({ "noble": 101 })"), -1);
  CHECK_EQ(With(R"({ "nobody": 1 })"), -1);
}

TEST_CASE("Investment - the game's nobles and wealthy invest, and its "
          "workers don't") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const ClassCounts& Invests = Game->Find("city")->Population.Invests;
  CHECK_GT(Invests[kNoble], 0);
  CHECK_GT(Invests[kWealthy], 0);
  CHECK_EQ(Invests[kPeasants], 0);
}

// ----------------------------------------------------------------- income

TEST_CASE("Investment - a class's income is what a head took home a minute "
          "after taxes, and the player is sent it with savings a head") {
  TownWorld World;
  const entt::entity Town = World.Found();
  auto& People = World.Registry.get<CityPopulationComponent>(Town);
  People.Wages[kPeasants] = 300;
  People.Taxes[kPeasants] = 10;
  People.Savings[kNoble] = 0;
  World.Buildings(Town).TicksToWork = 1;
  WorkBuildings(&World.Registry);
  // 2 of the 10 work: 300 less a tenth, shared by 10
  REQUIRE_EQ(World.Buildings(Town).Filled[0], 2);
  CHECK_EQ(People.Income[kPeasants], 54);
  CHECK_EQ(People.Income[kNoble], 0);

  People.Savings[kPeasants] = 25 * kMoneyPerCoin;
  World.Factory.SendCityPopulations();
  const std::vector<CityPopulationEvent> Sent =
      World.Inbox.TakePopulationEvents();
  REQUIRE_FALSE(Sent.empty());
  CHECK_EQ(Sent.back().Income[kPeasants], 54);
  // 25 coins among 10 heads
  CHECK_EQ(Sent.back().Savings[kPeasants], 2);
  CHECK_EQ(Sent.back().Living, People.Living);
}

TEST_CASE("Investment - the player is sent where each class's income comes "
          "from: its wages less taxes as one part, then its dividends from "
          "each building, and nothing for a class that earned none") {
  TownWorld World;
  const entt::entity Town = World.Found();
  auto& People = World.Registry.get<CityPopulationComponent>(Town);
  People.Wages[kPeasants] = 300;
  People.Taxes[kPeasants] = 10;
  // the peasants own the whole of the mill, which pays them what it makes
  World.Buildings(Town).Owners[0] = {
      {Town, static_cast<int32_t>(kPeasants), 100}};
  World.Buildings(Town).TicksToWork = 1;
  WorkBuildings(&World.Registry);
  const CityBuildingsComponent& Here = World.Buildings(Town);
  REQUIRE_EQ(Here.Staffed[0][kPeasants], 2);
  // 2 workers at 300 a tick, a tenth taken, over the turn
  constexpr int64_t kWages = 540 * kTicksPerWork;
  CHECK_EQ(Here.WagesTaken[kPeasants], kWages);
  const int64_t Dividend = Here.Dividend[0][kPeasants];
  REQUIRE_GT(Dividend, 0);

  World.Factory.SendCityPopulations();
  const std::vector<CityPopulationEvent> Sent =
      World.Inbox.TakePopulationEvents();
  REQUIRE_FALSE(Sent.empty());
  CHECK(Sent.back().Earnings[kPeasants] ==
        std::vector<SpreadShare>{{"Wages", kWages},
                                 {"Mill dividends", Dividend}});
  CHECK(Sent.back().Earnings[static_cast<std::size_t>(SocialClass::Skilled)]
            .empty());

  // with no one to work, a turn earns no wages, rather than keeping the last
  People.Heads[kPeasants] = 0;
  World.Buildings(Town).TicksToWork = 1;
  WorkBuildings(&World.Registry);
  CHECK_EQ(World.Buildings(Town).WagesTaken[kPeasants], 0);
}

// ---------------------------------------------------------------- funding

TEST_CASE("Investment - the player funds a level of a building in their tab "
          "city from their treasury, if they can afford it and it has room") {
  TownWorld World;
  const entt::entity Town = World.Found();
  World.Factory.Apply(FundBuildingCommand(1, "mill"));
  CHECK_EQ(MoneyOf(World.Registry, 1), 150);
  REQUIRE_EQ(World.Buildings(Town).Queue.size(), 1u);
  CHECK(World.Buildings(Town).Queue[0].Funders[0].IsState());
  World.Factory.Apply(FundBuildingCommand(1, "mill"));
  CHECK_EQ(MoneyOf(World.Registry, 1), 50);
  // not a third they can't afford, nor a building the city hasn't
  World.Factory.Apply(FundBuildingCommand(1, "mill"));
  World.Factory.Apply(FundBuildingCommand(1, "castle"));
  CHECK_EQ(MoneyOf(World.Registry, 1), 50);
  CHECK_EQ(World.Buildings(Town).Queue.size(), 2u);
}

TEST_CASE("Investment - the player is sent each building's profit, the "
          "state's share, what a level costs while it has room, and wages") {
  TownWorld World;
  const entt::entity Town = World.Found();
  CityBuildingsComponent& City = World.Buildings(Town);
  City.Profit[0] = 500;
  City.Owners[0].push_back({Town, static_cast<int32_t>(kNoble), 600});
  World.Registry.get<CityPopulationComponent>(Town).Wages[kPeasants] = 250;
  World.Factory.SendCityBuildings();
  std::vector<CityBuildingsEvent> Sent = World.Inbox.TakeBuildings();
  REQUIRE_FALSE(Sent.empty());
  const BuildingReport& Mill = Sent.back().Buildings[0];
  CHECK_EQ(Mill.Name, "mill");
  // 500 a tick is 5 coins a minute
  CHECK_EQ(Mill.Profit, 5);
  CHECK_EQ(Mill.StateShare, 25);
  CHECK_EQ(Mill.Cost, 100);
  // 600 paid, and 10 minutes of three quarters of 5 a minute
  CHECK_EQ(Mill.BuyPrice, 637);
  CHECK_EQ(Sent.back().Wages[kPeasants], 250);
  const std::string Named =
      World.Registry.get<CityNameComponent>(Town).Name;
  CHECK(Mill.Owners == std::vector<OwnerShare>{{"State", 200},
                                               {"Nobles of " + Named, 600}});
  // a holder once, by everything it paid; a city gone leaves its class
  // unnamed; a stake of nothing is no holder; a class past the list is the
  // last
  const entt::entity Gone = World.Registry.create();
  World.Registry.destroy(Gone);
  City.Owners[0].push_back({Town, static_cast<int32_t>(kNoble), 100});
  City.Owners[0].push_back({Gone, static_cast<int32_t>(kNoble), 50});
  City.Owners[0].push_back({Town, static_cast<int32_t>(kPeasants), 0});
  City.Owners[0].push_back({Town, 99, 10});
  World.Factory.SendCityBuildings();
  Sent = World.Inbox.TakeBuildings();
  REQUIRE_FALSE(Sent.empty());
  CHECK(Sent.back().Buildings[0].Owners ==
        std::vector<OwnerShare>{{"State", 200},
                                {"Nobles of " + Named, 700},
                                {"Nobles", 50},
                                {"Garrison of " + Named, 10}});
  City.Owners[0].resize(2);

  City.Levels[0] = City.MaxLevels[0];
  World.Factory.SendCityBuildings();
  Sent = World.Inbox.TakeBuildings();
  REQUIRE_FALSE(Sent.empty());
  CHECK_EQ(Sent.back().Buildings[0].Cost, 0);
}

TEST_CASE("Investment - private owners are bought out for what they paid "
          "and ten minutes of their share of the profit, into their savings") {
  entt::registry Registry;
  const entt::entity Town = Registry.create();
  auto& People = Registry.emplace<CityPopulationComponent>(Town);
  CityBuildingsComponent City = StartingBuildings(Spec(), Forest(0));
  CHECK_EQ(BuyOutPrice(City, 0), 0);
  City.Owners[0].push_back({Town, static_cast<int32_t>(kNoble), 200});
  // no profit: what they paid
  CHECK_EQ(BuyOutPrice(City, 0), 200);
  // 1000 a tick is 10 coins a minute, half of it theirs, for 10 minutes
  City.Profit[0] = 1000;
  CHECK_EQ(BuyOutPrice(City, 0), 250);
  // a loss is worth nothing more
  City.Profit[0] = -1000;
  CHECK_EQ(BuyOutPrice(City, 0), 200);
  City.Profit[0] = 1000;
  BuyOut(&Registry, &City, 0);
  CHECK_EQ(People.Savings[kNoble], 250 * kMoneyPerCoin);
  REQUIRE_EQ(City.Owners[0].size(), 1u);
  CHECK(City.Owners[0][0].IsState());
  CHECK_EQ(City.Owners[0][0].Paid, 400);
  CHECK_EQ(BuyOutPrice(City, 0), 0);
  CHECK_EQ(BuyOutPrice(City, 9), 0);
}

TEST_CASE("Investment - the player buys out a building's private owners "
          "from their treasury, if they can afford it") {
  TownWorld World;
  const entt::entity Town = World.Found();
  auto& Owners = World.Buildings(Town).Owners[0];
  Owners.push_back({Town, static_cast<int32_t>(kNoble), 300});
  World.Factory.Apply(BuySharesCommand(1, "mill"));
  // 300 is more than 250
  CHECK_EQ(Owners.size(), 2u);
  CHECK_EQ(MoneyOf(World.Registry, 1), 250);
  Owners[1].Paid = 150;
  World.Factory.Apply(BuySharesCommand(1, "mill"));
  CHECK_EQ(Owners.size(), 1u);
  CHECK_EQ(MoneyOf(World.Registry, 1), 100);
  CHECK_EQ(
      World.Registry.get<CityPopulationComponent>(Town).Savings[kNoble] >=
          150 * kMoneyPerCoin,
      true);
  // nothing left to buy
  World.Factory.Apply(BuySharesCommand(1, "mill"));
  CHECK_EQ(MoneyOf(World.Registry, 1), 100);
}

TEST_CASE("Investment - nothing is funded in another player's city") {
  TownWorld World;
  const entt::entity Theirs = World.Found(2);
  World.Factory.Apply(FundBuildingCommand(1, "mill"));
  CHECK(World.Buildings(Theirs).Queue.empty());
  World.Buildings(Theirs).Owners[0].push_back(
      {Theirs, static_cast<int32_t>(kNoble), 1});
  World.Factory.Apply(BuySharesCommand(1, "mill"));
  CHECK_EQ(World.Buildings(Theirs).Owners[0].size(), 2u);
  CHECK_EQ(MoneyOf(World.Registry, 1), 250);
}

TEST_CASE("Investment - the state hash sees who owns what, and what is "
          "queued") {
  TownWorld A;
  TownWorld B;
  A.Found();
  const entt::entity Town = B.Found();
  CHECK_EQ(HashSimulation(A.Registry), HashSimulation(B.Registry));
  B.Buildings(Town).Owners[0][0].Paid += 1;
  CHECK_NE(HashSimulation(A.Registry), HashSimulation(B.Registry));
  B.Buildings(Town).Owners[0][0].Paid -= 1;
  REQUIRE(FundLevel(&B.Buildings(Town), 0, Stake{}));
  CHECK_NE(HashSimulation(A.Registry), HashSimulation(B.Registry));
}

// --------------------------------------------------------- the blueprint

TEST_CASE("Investment - a building's cost and points are read, none "
          "without them, and refused out of range") {
  std::string Why;
  const std::optional<EntityCatalogue> Read = Catalogue(&Why);
  REQUIRE_MESSAGE(Read.has_value(), Why);
  const BuildingSpec& Mill = Read->Find("town")->Buildings.Buildings[0];
  CHECK_EQ(Mill.Cost, 100);
  CHECK_EQ(Mill.Points, 5);

  const auto With = [](const std::string& Fields) {
    std::string Json = R"({ "destroy_label": "DES", "blueprints": [
      { "name": "town", "label": "TOWN", "archetype": "city",
        "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
        "units_per_minute": 0, "buildings": { "rings": 0, "list": [
          { "name": "mill", "label": "Mill", "staff": { "peasants": 1 },
            "levels": 1)" + Fields + " } ] } } ] }";
    std::string Why;
    const std::optional<EntityCatalogue> Got =
        EntityCatalogue::Parse(Json, &Why);
    return Got.has_value() ? std::string() : Why;
  };
  CHECK_EQ(With(""), "");
  CHECK_NE(With(R"(, "cost": -1)").find("cost"), std::string::npos);
  CHECK_NE(With(R"(, "points": -1)").find("points"), std::string::npos);
  CHECK_NE(With(R"(, "points": "a")").find("wrong type"), std::string::npos);
}

TEST_CASE("Investment - the game's buildings all cost something to add a "
          "level to, and take construction") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  for (const BuildingSpec& Building : Game->Find("city")->Buildings.Buildings) {
    CAPTURE(Building.Name);
    CHECK_GT(Building.Cost, 0);
    CHECK_GT(Building.Points, 0);
  }
}

TEST_CASE("Investment - the player is sent where each class works, and for a "
          "class that invests what it owns, by kind of building in any city") {
  TownWorld World;
  const entt::entity Town = World.Found();
  // another city, with the same buildings
  const entt::entity Other = World.Registry.create();
  World.Registry.emplace<CityBuildingsComponent>(Other, World.Buildings(Town));
  auto& People = World.Registry.get<CityPopulationComponent>(Town);
  People.Invests[kNoble] = 20;
  CityBuildingsComponent& Here = World.Buildings(Town);
  Here.Staffed[0][kPeasants] = 4;
  Here.Idle[kPeasants] = 3;
  // the nobles own 300 of the mill here, 100 more of the one in another city,
  // and a stake in it that isn't theirs, nor the state's
  Here.Owners[0].push_back({Town, static_cast<int32_t>(kNoble), 300});
  Here.Owners[0].push_back({Other, static_cast<int32_t>(kNoble), 50});
  World.Buildings(Other).Owners[0].push_back(
      {Town, static_cast<int32_t>(kNoble), 100});
  World.Factory.SendCityPopulations();
  const std::vector<CityPopulationEvent> Sent =
      World.Inbox.TakePopulationEvents();
  REQUIRE_FALSE(Sent.empty());
  const CityPopulationEvent& Event = Sent.back();
  CHECK_EQ(Event.Invests[kNoble], 20);
  CHECK(Event.Spread[kPeasants] ==
        std::vector<SpreadShare>{{"Mill", 4}, {"Unemployed", 3}});
  CHECK(Event.Spread[kNoble] == std::vector<SpreadShare>{{"Mill", 400}});
  // a class with no work and no stakes has nothing
  CHECK(Event.Spread[static_cast<std::size_t>(SocialClass::Skilled)].empty());
}
