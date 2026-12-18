// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>

#include <entt/entt.hpp>

#include "TestResources.h"
#include "sim/CityBuildings.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/Villages.h"

// a village feeds itself: up to its food slots of its idle peasants work its
// own land, with no building, and are paid what they make

namespace {
constexpr auto kPeasants = static_cast<std::size_t>(SocialClass::Peasants);
constexpr int32_t kTicksPerMinute = 1200;

// a settlement of Heads peasants with a quarry of Quarries places, and as a
// village, FoodSlots of them make a meat a minute each when idle
struct Settled {
  entt::registry Registry;
  entt::entity Entity;

  Settled(int32_t Heads, int32_t Quarries, std::optional<int32_t> FoodSlots) {
    BuildingSpec Quarry;
    Quarry.Name = Quarry.Label = "quarry";
    Quarry.Levels = Quarries;
    Quarry.Staff[kPeasants] = 1;
    Quarry.PerMinute = Rates({{kStone, 100}});
    Quarry.Inputs = Quarry.Upkeep = Rates();
    BuildingsSpec Spec;
    Spec.Buildings = {Quarry};
    Entity = Registry.create();
    Registry.emplace<TransformComponent>(Entity, Vec3::UnitY(),
                                         Vec3::UnitY());
    CityPopulationComponent People;
    People.Heads[kPeasants] = Heads;
    People.Wages[kPeasants] = 1;
    Registry.emplace<CityPopulationComponent>(Entity, People);
    Registry.emplace<CityStockComponent>(Entity, StartingStock(TestGoods()));
    Registry.emplace<CityBuildingsComponent>(Entity,
                                             StartingBuildings(Spec, {}));
    if (FoodSlots.has_value()) {
      VillageSpec Village;
      Village.FoodSlots = *FoodSlots;
      Village.Food = Rates({{kMeat, 100}});
      Registry.emplace<VillageComponent>(Entity, entt::null, Village);
    }
  }

  void Work(int32_t Ticks) {
    for (int32_t i = 0; i < Ticks; ++i) WorkBuildings(&Registry);
  }
  int32_t Meat() const {
    return Registry.get<CityStockComponent>(Entity).Stock[kMeat];
  }
  int64_t Savings() const {
    return Registry.get<CityPopulationComponent>(Entity).Savings[kPeasants];
  }
};
}  // namespace

TEST_CASE("Village food - its idle peasants work its land up to its food "
          "slots, and are paid what they make") {
  Settled Village(10, 3, 5);
  Settled City(10, 3, std::nullopt);
  const int32_t Before = Village.Meat();
  Village.Work(kTicksPerMinute);
  City.Work(kTicksPerMinute);
  // seven idle, five of them farming, a meat a minute each
  CHECK_EQ(Village.Meat(), Before + 5);
  CHECK_EQ(Village.Registry.get<CityStockComponent>(Village.Entity)
               .Supply[kMeat],
           500);
  // a city has no food slots
  CHECK_EQ(City.Meat(), Before);
  CHECK_GT(Village.Savings(), City.Savings());
}

TEST_CASE("Village food - a building's workers don't farm, so only the idle "
          "fill the slots") {
  Settled Busy(10, 8, 5);
  const int32_t Before = Busy.Meat();
  Busy.Work(kTicksPerMinute);
  CHECK_EQ(Busy.Meat(), Before + 2);

  Settled Employed(10, 10, 5);
  Employed.Work(kTicksPerMinute);
  CHECK_EQ(Employed.Meat(), Before);
}

TEST_CASE("Village food - its farmers are not unemployed, so a village "
          "with no more idle than its slots has no unemployment") {
  Settled Village(10, 3, 5);
  Village.Work(kTicksPerMinute);
  const auto& Buildings =
      Village.Registry.get<CityBuildingsComponent>(Village.Entity);
  const auto& People =
      Village.Registry.get<CityPopulationComponent>(Village.Entity);
  const auto& Stock = Village.Registry.get<CityStockComponent>(Village.Entity);
  CHECK_EQ(Buildings.Idle[kPeasants], 2);
  const auto Unemployed = [&]() {
    for (const CityProblem& Problem :
         FindProblems(Buildings, People, Stock)) {
      if (Problem.Kind == ProblemKind::Idle) return true;
    }
    return false;
  };
  CHECK(Unemployed());

  Settled Fed(8, 3, 5);
  Fed.Work(kTicksPerMinute);
  CHECK_EQ(Fed.Registry.get<CityBuildingsComponent>(Fed.Entity)
               .Idle[kPeasants],
           0);
  for (const CityProblem& Problem :
       FindProblems(Fed.Registry.get<CityBuildingsComponent>(Fed.Entity),
                    Fed.Registry.get<CityPopulationComponent>(Fed.Entity),
                    Fed.Registry.get<CityStockComponent>(Fed.Entity))) {
    CHECK(Problem.Kind != ProblemKind::Idle);
  }
}

TEST_CASE("Village food - a village with no slots, or no food, makes "
          "nothing on its land") {
  Settled NoSlots(10, 3, 0);
  const int32_t Before = NoSlots.Meat();
  NoSlots.Work(kTicksPerMinute);
  CHECK_EQ(NoSlots.Meat(), Before);

  Settled NoFood(10, 3, 5);
  NoFood.Registry.get<VillageComponent>(NoFood.Entity).Spec.Food.clear();
  NoFood.Work(kTicksPerMinute);
  CHECK_EQ(NoFood.Meat(), Before);
}

TEST_CASE("Village food - its slots are in the state hash") {
  Settled One(10, 3, 5);
  Settled Two(10, 3, 6);
  CHECK_NE(HashSimulation(One.Registry), HashSimulation(Two.Registry));
  Two.Registry.get<VillageComponent>(Two.Entity).Spec.FoodSlots = 5;
  CHECK_EQ(HashSimulation(One.Registry), HashSimulation(Two.Registry));
  Two.Registry.get<VillageComponent>(Two.Entity).Spec.Food[kMeat] = 50;
  CHECK_NE(HashSimulation(One.Registry), HashSimulation(Two.Registry));
}

TEST_CASE("Village food - a blueprint's food is read from its goods, and "
          "slots out of range or an unknown good are refused") {
  const auto Catalogue = [](const std::string& Food) {
    return "{ \"destroy_label\": \"DES\", " + TestGoodsJson() +
           R"("blueprints": [ { "name": "v", "label": "V",
      "archetype": "city", "biomes": [ "Plains" ], "pick_radius": 0.01,
      "pick_height": 0.01, "units_per_minute": 0,
      "village": { "max_per_city": 1, "cap_share": 10, "floor": 1,
                   "radius": 1, "cost": 1, "settlers": 1, )" +
           Food + " } } ] }";
  };
  std::string Why;
  const std::optional<EntityCatalogue> Read = EntityCatalogue::Parse(
      Catalogue(R"("food_slots": 4, "food": { "meat": 0.25 })"), &Why);
  REQUIRE_MESSAGE(Read.has_value(), Why);
  const VillageSpec& Spec = *Read->Find("v")->Village;
  CHECK_EQ(Spec.FoodSlots, 4);
  CHECK(Spec.Food == Rates({{kMeat, 25}}));

  CHECK_FALSE(EntityCatalogue::Parse(
                  Catalogue(R"("food_slots": -1, "food": {})"), &Why)
                  .has_value());
  CHECK_NE(Why.find("food_slots"), std::string::npos);
  CHECK_FALSE(EntityCatalogue::Parse(
                  Catalogue(R"("food_slots": 1, "food": { "manna": 1 })"),
                  &Why)
                  .has_value());
  CHECK_NE(Why.find("manna"), std::string::npos);
}

TEST_CASE("Village food - the game's village feeds its settlers a basic "
          "food from its land") {
  std::string Why;
  const std::optional<EntityCatalogue> Real =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Real.has_value(), Why);
  const EntityBlueprint* Village = Real->Find("village");
  REQUIRE(Village != nullptr);
  const VillageSpec& Spec = *Village->Village;
  // what the slots make of a food peasants need, against what the settlers
  // eat of it
  const NeedSpec& Food = Village->Population.Needs[kPeasants][0].front();
  int64_t Made = 0;
  for (const int32_t Good : Food.Goods) {
    Made += int64_t{Spec.Food[Good]} *
            std::min(Spec.FoodSlots, Spec.Settlers);
  }
  CHECK_GE(Made, int64_t{Food.Amount} * Spec.Settlers);
}
