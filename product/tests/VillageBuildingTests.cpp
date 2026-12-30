// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
#include <string>

#include <entt/entt.hpp>

#include "TestResources.h"
#include "sim/CityBuildings.h"
#include "sim/CityHousing.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/Villages.h"

// a village's one building, its specialisation: no level cap, its first
// level the state's, and more levels funded by its player's investors and
// built by the village itself, a little a minute

namespace {
constexpr auto kPeasants = static_cast<std::size_t>(SocialClass::Peasants);
constexpr auto kNoble = static_cast<std::size_t>(SocialClass::Noble);
constexpr int32_t kTicksPerMinute = 1200;
constexpr int kPlayer = 1;

// a camp of a level, 5 peasants a level each making a stone a minute, costing
// 100 and 5 points a level
BuildingsSpec Camp() {
  BuildingSpec Camp;
  Camp.Name = Camp.Label = "camp";
  Camp.Levels = 1;
  Camp.Staff[kPeasants] = 5;
  Camp.Cost = 100;
  Camp.Points = 5;
  Camp.PerMinute = Rates({{kStone, 100}});
  Camp.Inputs = Camp.Upkeep = Rates();
  BuildingsSpec Out;
  Out.Buildings = {Camp};
  return Out;
}

// a placed settlement of the player's, of Heads peasants and Nobles nobles,
// with Buildings
entt::entity Settle(entt::registry* Registry, int32_t Heads, int32_t Nobles,
                    const BuildingsSpec& Buildings) {
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Vec3::UnitY(), Vec3::UnitY());
  Registry->emplace<OwnershipComponent>(Entity, kPlayer);
  CityPopulationComponent People;
  People.Heads[kPeasants] = Heads;
  People.Heads[kNoble] = Nobles;
  People.Wages[kPeasants] = 1;
  Registry->emplace<CityPopulationComponent>(Entity, People);
  Registry->emplace<CityStockComponent>(Entity, StartingStock(TestGoods()));
  Registry->emplace<CityBuildingsComponent>(
      Entity, StartingBuildings(Buildings, {}));
  return Entity;
}

// a village of 20 peasants with a camp, building Construction hundredths of
// a point a minute
entt::entity Village(entt::registry* Registry, int32_t Construction,
                     entt::entity Parent = entt::null) {
  const entt::entity Entity = Settle(Registry, 20, 0, Camp());
  VillageSpec Spec;
  Spec.Construction = Construction;
  Registry->emplace<VillageComponent>(Entity, Parent, Spec);
  return Entity;
}

void Play(entt::registry* Registry, int32_t Ticks) {
  for (int32_t i = 0; i < Ticks; ++i) {
    WorkBuildings(Registry);
    AdvanceCityProjects(Registry);
  }
}

CityBuildingsComponent& Buildings(entt::registry* Registry,
                                  entt::entity Of) {
  return Registry->get<CityBuildingsComponent>(Of);
}
}  // namespace

TEST_CASE("Village building - a village builds a queued level itself, at "
          "its construction a minute, and its funder owns a share") {
  entt::registry Registry;
  const entt::entity Hamlet = Village(&Registry, 200);
  const Stake Funder{static_cast<entt::entity>(99),
                     static_cast<int32_t>(kNoble), 100};
  REQUIRE(FundLevel(&Buildings(&Registry, Hamlet), 0, Funder));
  // two points a minute: five points take two and a half minutes
  Play(&Registry, 2 * kTicksPerMinute);
  CHECK_EQ(Buildings(&Registry, Hamlet).Levels[0], 1);
  Play(&Registry, kTicksPerMinute);
  CHECK_EQ(Buildings(&Registry, Hamlet).Levels[0], 2);
  CHECK(Buildings(&Registry, Hamlet).Queue.empty());
  const auto& Owners = Buildings(&Registry, Hamlet).Owners[0];
  REQUIRE_EQ(Owners.size(), 2u);
  CHECK(Owners[0].IsState());
  CHECK_EQ(Owners[1], Funder);
}

TEST_CASE("Village building - nothing is built towards no queued level, and "
          "a village or city that doesn't build never builds one") {
  entt::registry Registry;
  const entt::entity Idle = Village(&Registry, 200);
  const entt::entity Still = Village(&Registry, 0);
  const entt::entity Town = Settle(&Registry, 20, 0, Camp());
  Play(&Registry, kTicksPerMinute);
  CHECK_EQ(Buildings(&Registry, Idle).Built, 0);
  CHECK_EQ(Buildings(&Registry, Idle).QueueDone, 0);

  const Stake Funder{entt::null, 0, 100};
  REQUIRE(FundLevel(&Buildings(&Registry, Still), 0, Funder));
  REQUIRE(FundLevel(&Buildings(&Registry, Town), 0, Funder));
  Play(&Registry, 5 * kTicksPerMinute);
  CHECK_EQ(Buildings(&Registry, Still).Levels[0], 1);
  CHECK_EQ(Buildings(&Registry, Town).Levels[0], 1);
  CHECK_EQ(Buildings(&Registry, Town).Queue.size(), 1u);
}

TEST_CASE("Village building - its city's investors fund more levels of a "
          "village's building, from the player's one pool") {
  entt::registry Registry;
  // a city of nobles with nothing of their own to build, putting all their
  // savings in
  const entt::entity City = Settle(&Registry, 0, 1, BuildingsSpec{});
  auto& Nobles = Registry.get<CityPopulationComponent>(City);
  Nobles.Savings[kNoble] = 1000 * kMoneyPerCoin;
  Nobles.Invests[kNoble] = 100;
  const entt::entity Hamlet = Village(&Registry, 500, City);
  Play(&Registry, 3 * kTicksPerMinute);
  const auto& Owners = Buildings(&Registry, Hamlet).Owners[0];
  CHECK_GE(Buildings(&Registry, Hamlet).Levels[0], 2);
  REQUIRE_GE(Owners.size(), 2u);
  CHECK(Owners[0].IsState());
  CHECK_EQ(Owners[1].City, City);
  CHECK_EQ(Owners[1].Class, static_cast<int32_t>(kNoble));
}

TEST_CASE("Village building - its construction is read and in the state "
          "hash, and one out of range is refused") {
  entt::registry One;
  entt::registry Two;
  Village(&One, 200);
  const entt::entity Other = Village(&Two, 300);
  CHECK_NE(HashSimulation(One), HashSimulation(Two));
  Two.get<VillageComponent>(Other).Spec.Construction = 200;
  CHECK_EQ(HashSimulation(One), HashSimulation(Two));

  const auto Catalogue = [](const std::string& Construction) {
    return R"({ "destroy_label": "DES", "blueprints": [ { "name": "v",
      "label": "V", "archetype": "city", "biomes": [ "Plains" ],
      "pick_radius": 0.01, "pick_height": 0.01, "units_per_minute": 0,
      "village": { "max_per_city": 1, "cap_share": 10, "floor": 1,
                   "radius": 1, "cost": 1, "settlers": 1,
                   "construction": )" +
           Construction + " } } ] }";
  };
  std::string Why;
  const std::optional<EntityCatalogue> Read =
      EntityCatalogue::Parse(Catalogue("1.5"), &Why);
  REQUIRE_MESSAGE(Read.has_value(), Why);
  CHECK_EQ(Read->Find("v")->Village->Construction, 150);
  CHECK_FALSE(EntityCatalogue::Parse(Catalogue("-1"), &Why).has_value());
  CHECK_NE(Why.find("construction"), std::string::npos);
}

TEST_CASE("Village building - the game's specialisations have no level cap, "
          "and its villages build") {
  std::string Why;
  const std::optional<EntityCatalogue> Real =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Real.has_value(), Why);
  const EntityBlueprint* Village = Real->Find("village");
  REQUIRE(Village != nullptr);
  CHECK_GT(Village->Village->Construction, 0);
  for (const BuildingSpec& Building : Village->Buildings.Buildings) {
    CAPTURE(Building.Name);
    CHECK_FALSE(Building.IsLand());
    CHECK_FALSE(Building.Coastal);
    CHECK_GT(Building.Cost, 0);
    CHECK_GT(Building.Points, 0);
  }
}
