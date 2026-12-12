// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <entt/entt.hpp>

#include "TestResources.h"
#include "sim/CityBuildings.h"
#include "sim/TransformComponent.h"

// the economy's turns: a city works once every WorkEvery ticks, covering
// all of them, and cities' turns are spread across the second

namespace {
constexpr auto kUnskilled = static_cast<std::size_t>(SocialClass::Unskilled);

// a city of 10 lumberjacks, each cutting a wood a minute, working once
// every Every ticks
entt::entity Camp(entt::registry* Registry, int32_t Every) {
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Vec3::UnitY(), Vec3::UnitY());
  CityPopulationComponent People;
  People.Heads[kUnskilled] = 10;
  Registry->emplace<CityPopulationComponent>(Entity, People);
  Registry->emplace<CityStockComponent>(Entity, StartingStock(TestGoods()));
  BuildingsSpec Spec;
  BuildingSpec Lumberjack;
  Lumberjack.Name = Lumberjack.Label = "lumberjack";
  Lumberjack.Levels = 10;
  Lumberjack.Staff[kUnskilled] = 1;
  Lumberjack.PerMinute = Rates({{kWood, 100}});
  Lumberjack.Inputs = Lumberjack.Upkeep = Rates();
  Spec.Buildings = {Lumberjack};
  CityBuildingsComponent& Buildings = Registry->emplace<CityBuildingsComponent>(
      Entity, StartingBuildings(Spec, {}));
  Buildings.WorkEvery = Every;
  return Entity;
}

int32_t Wood(const entt::registry& Registry, entt::entity City) {
  return Registry.get<CityStockComponent>(City).Stock[kWood];
}

void Work(entt::registry* Registry, int Ticks) {
  for (int i = 0; i < Ticks; ++i) WorkBuildings(Registry);
}
}  // namespace

TEST_CASE("a second's turns make what every tick would") {
  entt::registry Registry;
  const entt::entity EveryTick = Camp(&Registry, 1);
  const entt::entity EverySecond = Camp(&Registry, kTicksPerWork);
  // a minute of ticks: 10 wood each
  Work(&Registry, 60 * kTicksPerWork);
  CHECK_EQ(Wood(Registry, EveryTick), 10);
  CHECK_EQ(Wood(Registry, EverySecond), 10);
  const auto& Stock = Registry.get<CityStockComponent>(EverySecond);
  CHECK_EQ(Stock.Supply[kWood], 1000);
}

TEST_CASE("a city works only on its turn, and then for the whole turn") {
  entt::registry Registry;
  const entt::entity City = Camp(&Registry, kTicksPerWork);
  auto& Buildings = Registry.get<CityBuildingsComponent>(City);
  // its first turn is the first tick, then every kTicksPerWork after
  Work(&Registry, 1);
  CHECK_EQ(Buildings.TicksToWork, kTicksPerWork);
  Work(&Registry, kTicksPerWork - 1);
  const auto& Stock = Registry.get<CityStockComponent>(City);
  const int64_t Before = Stock.Progress[kWood];
  Work(&Registry, 1);
  // one more turn: kTicksPerWork ticks of 10 workers at 100 a minute
  CHECK_EQ(Stock.Progress[kWood] - Before, int64_t{1000} * kTicksPerWork);
}

TEST_CASE("cities' first turns are spread across the second by entity") {
  entt::registry Registry;
  CityBuildingsComponent First;
  CityBuildingsComponent Second;
  CityBuildingsComponent Wrapped;
  StaggerWork(&First, Registry.create());
  StaggerWork(&Second, Registry.create());
  for (int i = 2; i < kTicksPerWork; ++i) Registry.create();
  StaggerWork(&Wrapped, Registry.create());
  CHECK_EQ(First.WorkEvery, kTicksPerWork);
  CHECK_EQ(First.TicksToWork, 1);
  CHECK_EQ(Second.TicksToWork, 2);
  // the 21st entity takes the first's turn again
  CHECK_EQ(Wrapped.TicksToWork, 1);
}

TEST_CASE("a city working every 0 ticks works every tick") {
  entt::registry Registry;
  const entt::entity City = Camp(&Registry, 0);
  Work(&Registry, 60 * kTicksPerWork);
  CHECK_EQ(Wood(Registry, City), 10);
}
