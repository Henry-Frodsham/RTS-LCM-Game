// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
#include <string>

#include <entt/entt.hpp>

#include "TestResources.h"
#include "sim/CityBuildings.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"

// wages: who a building hires at them, how they drift towards balance, and
// buildings falling into disrepair when they can't pay

namespace {
constexpr auto kPeasants = static_cast<std::size_t>(SocialClass::Peasants);
constexpr auto kSkilled = static_cast<std::size_t>(SocialClass::Skilled);
constexpr int32_t kTicksPerSecond = 20;
constexpr int32_t kTicksToDecay = 300 * kTicksPerSecond;

// a quarry of Quarries levels, each a quarryman making a stone a minute,
// worth 10 at stone's base, then a guard post of Guards levels, each a guard
// making nothing
CityBuildingsComponent Buildings(int32_t Quarries, int32_t Guards) {
  BuildingSpec Quarry;
  Quarry.Name = Quarry.Label = "quarry";
  Quarry.Levels = Quarries;
  Quarry.Staff[kPeasants] = 1;
  Quarry.PerMinute = Rates({{kStone, 100}});
  Quarry.Inputs = Quarry.Upkeep = Rates();
  BuildingSpec Guard = Quarry;
  Guard.Name = Guard.Label = "guard";
  Guard.Levels = Guards;
  Guard.PerMinute = Rates();
  BuildingsSpec Spec;
  Spec.Buildings = {Quarry, Guard};
  CityBuildingsComponent City = StartingBuildings(Spec, {});
  ResourceCounts Prices;
  for (const ResourceSpec& Good : TestGoods()) {
    Prices.push_back(Good.BasePrice);
  }
  RankBuildings(&City, Prices);
  return City;
}

ClassCounts Peasants(int32_t Count) {
  ClassCounts Counts{};
  Counts[kPeasants] = Count;
  return Counts;
}

// a placed city of Heads peasants, paid Wage, with Buildings
entt::entity City(entt::registry* Registry, int32_t Heads, int32_t Wage,
                  const CityBuildingsComponent& Buildings) {
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Vec3::UnitY(), Vec3::UnitY());
  CityPopulationComponent People;
  People.Heads[kPeasants] = Heads;
  People.Wages[kPeasants] = Wage;
  People.Savings.fill(kRich);
  Registry->emplace<CityPopulationComponent>(Entity, People);
  Registry->emplace<CityStockComponent>(Entity, StartingStock(TestGoods()));
  Registry->emplace<CityBuildingsComponent>(Entity, Buildings);
  return Entity;
}

// fills City from Heads once each building's Staffing has settled at Wages:
// all its places while it pays them, none while it doesn't
void Settle(CityBuildingsComponent* City, const ClassCounts& Heads,
            const ClassCounts& Wages) {
  for (int32_t Step = 0; Step < 100 / kStaffingStep; ++Step) {
    AdjustStaffing(City, Wages);
  }
  FillBuildings(City, Heads);
}

void Work(entt::registry* Registry, int32_t Ticks) {
  for (int32_t i = 0; i < Ticks; ++i) WorkBuildings(Registry);
}
}  // namespace

// ------------------------------------------------------------------ hiring

TEST_CASE("Wages - a building hires only while a worker's work is worth "
          "its wage, and a service always hires") {
  CityBuildingsComponent City = Buildings(3, 2);
  // a quarryman's stone is worth 10 coins a minute: 1000 hundredths
  Settle(&City, Peasants(6), Peasants(1000));
  CHECK_EQ(City.Filled[0], 3);
  CHECK_EQ(City.Filled[1], 2);
  CHECK_EQ(City.Idle[kPeasants], 1);

  Settle(&City, Peasants(6), Peasants(1001));
  CHECK_EQ(City.Filled[0], 0);
  CHECK_EQ(City.Filled[1], 2);
  CHECK_EQ(City.Idle[kPeasants], 4);
  CHECK_EQ(City.Staffed[1][kPeasants], 2);

  // with no wage, anything hires
  Settle(&City, Peasants(6), ClassCounts{});
  CHECK_EQ(City.Filled[0], 3);
}

TEST_CASE("Wages - a building hires or lets go a step of its places at each "
          "ranking, as it pays or doesn't, rather than all at once") {
  // 3 quarries of a quarryman each, whose stone is worth 1000 a minute
  CityBuildingsComponent City = Buildings(3, 2);
  REQUIRE_EQ(City.Staffing[0], 100);
  FillBuildings(&City, Peasants(6));
  CHECK_EQ(City.Filled[0], 3);
  // too dear: a quarter fewer places, rounded up, each ranking, to none
  for (const auto [Share, Hired] : {std::pair{75, 3}, std::pair{50, 2},
                                    std::pair{25, 1}, std::pair{0, 0},
                                    std::pair{0, 0}}) {
    CAPTURE(Share);
    AdjustStaffing(&City, Peasants(1001));
    CHECK_EQ(City.Staffing[0], Share);
    FillBuildings(&City, Peasants(6));
    CHECK_EQ(City.Filled[0], Hired);
    // the guard post, a service, always pays
    CHECK_EQ(City.Staffing[1], 100);
    CHECK_EQ(City.Filled[1], 2);
  }
  // paying again, back a step at a time, to all its places and no further
  for (const int32_t Share : {25, 50, 75, 100, 100}) {
    AdjustStaffing(&City, Peasants(1000));
    CHECK_EQ(City.Staffing[0], Share);
  }
  FillBuildings(&City, Peasants(6));
  CHECK_EQ(City.Filled[0], 3);
}

TEST_CASE("Wages - a building with no staffing share kept hires all its "
          "places, and one out of range is held to it") {
  CityBuildingsComponent City = Buildings(4, 0);
  City.Staffing.clear();
  CHECK_EQ(City.Wanted(0, kPeasants), 4);
  City.Staffing = {250, 100};
  CHECK_EQ(City.Wanted(0, kPeasants), 4);
  City.Staffing = {-30, 100};
  CHECK_EQ(City.Wanted(0, kPeasants), 0);
  // a share of one head is a whole one
  City.Staffing = {1, 100};
  CHECK_EQ(City.Wanted(0, kPeasants), 1);
  CHECK_EQ(City.Wanted(0, kSkilled), 0);
  // ranking makes a share for each building it lacks one for
  City.Staffing.clear();
  AdjustStaffing(&City, Peasants(2000));
  REQUIRE_EQ(City.Staffing.size(), City.Buildings.size());
  CHECK_EQ(City.Staffing[0], 100 - kStaffingStep);
}

TEST_CASE("Wages - a building of mixed staff pays their average wage") {
  CityBuildingsComponent City = Buildings(1, 0);
  // one quarryman and one mason: two workers' stone, 2000, against both
  City.Buildings[0].Staff[kSkilled] = 1;
  ClassCounts Wages = Peasants(1000);
  Wages[kSkilled] = 1000;
  CHECK(Pays(City, 0, Wages));
  Wages[kSkilled] = 1001;
  CHECK_FALSE(Pays(City, 0, Wages));
  CHECK(Pays(City, 1, Wages));
}

// ------------------------------------------------------------------- drift

TEST_CASE("Wages - fall while more of a class are idle than the slack and a "
          "building would hire them cheaper, rise while none are and a "
          "building that pays has room, and stay put at balance") {
  // a quarry of 10 and a second of 3 that pays only below 1000, after the
  // guard post
  CityBuildingsComponent City = Buildings(10, 0);
  City.Buildings.push_back(City.Buildings[0]);
  City.Buildings[2].PerMinute = Rates({{kWood, 100}});
  City.Levels.push_back(3);
  City.MaxLevels.push_back(kNoLevelCap);
  City.Filled.push_back(0);
  City.Staffed.push_back({});
  City.Worth.push_back(0);
  City.Order.push_back(2);
  ResourceCounts Prices;
  for (const ResourceSpec& Good : TestGoods()) Prices.push_back(Good.BasePrice);
  Prices[kWood] = 9;
  RankBuildings(&City, Prices);
  CityPopulationComponent People;
  const auto After = [&City, &People](int32_t Heads, int32_t Wage) {
    People.Heads = Peasants(Heads);
    People.Wages = Peasants(Wage);
    Settle(&City, People.Heads, People.Wages);
    DriftWages(&People, City, kTicksPerSecond);
    return People.Wages[kPeasants];
  };
  // a percent a second: 3 of 13 idle, and the second quarry hires below 1000
  CHECK_EQ(After(13, 1000), 990);
  CHECK_EQ(After(5, 1000), 1010);
  CHECK_EQ(After(10, 1000), 1000);
  // 1 idle of 11 is within the slack
  CHECK_EQ(After(11, 1000), 1000);
  // and only once a second
  People.Wages = Peasants(1000);
  Settle(&City, People.Heads = Peasants(13), People.Wages);
  DriftWages(&People, City, kTicksPerSecond - 1);
  CHECK_EQ(People.Wages[kPeasants], 1000);
  DriftWages(&People, City, 1);
  CHECK_EQ(People.Wages[kPeasants], 990);
}

TEST_CASE("Wages - don't fall for idle heads no building would hire at any "
          "wage") {
  // a quarry whose stone is worth nothing
  CityBuildingsComponent City = Buildings(3, 0);
  City.Worth[0] = 0;
  CityPopulationComponent People;
  People.Heads = Peasants(10);
  People.Wages = Peasants(1000);
  Settle(&City, People.Heads, People.Wages);
  REQUIRE_EQ(City.Idle[kPeasants], 10);
  DriftWages(&People, City, kTicksPerSecond);
  CHECK_EQ(People.Wages[kPeasants], 1000);
}

TEST_CASE("Wages - move at least a hundredth, never fall below one, and "
          "don't rise for places no building can pay for") {
  CityBuildingsComponent City = Buildings(3, 0);
  CityPopulationComponent People;
  const auto After = [&City, &People](int32_t Heads, int32_t Wage) {
    People.Heads = Peasants(Heads);
    People.Wages = Peasants(Wage);
    Settle(&City, People.Heads, People.Wages);
    DriftWages(&People, City, kTicksPerSecond);
    return People.Wages[kPeasants];
  };
  CHECK_EQ(After(2, 50), 51);
  // the quarry can't pay 1001, but would pay less
  CHECK_EQ(After(5, 1001), 991);
  CHECK_EQ(After(5, 50), 50);
  City.Worth[0] = 1;
  CHECK_EQ(After(5, 2), 1);
  CHECK_EQ(After(5, 1), 1);
  // the quarry can't pay 2000, so its empty places don't count
  City.Worth[0] = 1000;
  CHECK_EQ(After(0, 2000), 2000);
}

// -------------------------------------------------------------- disrepair

TEST_CASE("Wages - a building that can't pay loses a level every five "
          "minutes, down to none, and a service never does") {
  entt::registry Registry;
  // no one to hire, so the wage stays where it can't be paid
  const entt::entity Town = City(&Registry, 0, 2000, Buildings(2, 2));
  const CityBuildingsComponent& Built =
      Registry.get<CityBuildingsComponent>(Town);
  Work(&Registry, kTicksToDecay - 1);
  CHECK_EQ(Built.Levels[0], 2);
  Work(&Registry, 1);
  CHECK_EQ(Built.Levels[0], 1);
  Work(&Registry, 2 * kTicksToDecay);
  CHECK_EQ(Built.Levels[0], 0);
  CHECK_EQ(Built.Levels[1], 2);
}

TEST_CASE("Wages - a building that can pay again starts its count over") {
  entt::registry Registry;
  const entt::entity Town = City(&Registry, 0, 2000, Buildings(2, 0));
  const CityBuildingsComponent& Built =
      Registry.get<CityBuildingsComponent>(Town);
  Work(&Registry, kTicksToDecay - 1);
  Registry.get<CityPopulationComponent>(Town).Wages[kPeasants] = 500;
  Work(&Registry, 1);
  CHECK_EQ(Built.Losing[0], 0);
  Registry.get<CityPopulationComponent>(Town).Wages[kPeasants] = 2000;
  Work(&Registry, kTicksToDecay - 1);
  CHECK_EQ(Built.Levels[0], 2);
}

// ------------------------------------------------------------ determinism

TEST_CASE("Wages - two simulations pay and drift alike") {
  entt::registry A;
  entt::registry B;
  for (entt::registry* World : {&A, &B}) {
    City(World, 7, 900, Buildings(4, 2));
    City(World, 2, 1200, Buildings(1, 3));
  }
  Work(&A, 3000);
  Work(&B, 3000);
  CHECK_EQ(HashSimulation(A), HashSimulation(B));
}

// ---------------------------------------------------------- the blueprint

TEST_CASE("Wages - the game's guard posts and builders' yards are services, "
          "and its other buildings make something") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  for (const BuildingSpec& Building : Game->Find("city")->Buildings.Buildings) {
    CAPTURE(Building.Name);
    CHECK_EQ(Building.IsService(), Building.Name == "guard_post" ||
                                       Building.Name == "builders_yard");
  }
}
