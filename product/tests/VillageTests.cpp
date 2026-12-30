// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <optional>
#include <string>
#include <vector>

#include "sim/Caravans.h"
#include "sim/CityBuildings.h"
#include "sim/CityPopulation.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/Villages.h"

namespace {
VillageSpec Spec(int32_t CapShare, int32_t Floor) {
  VillageSpec Out;
  Out.MaxPerCity = 3;
  Out.CapShare = CapShare;
  Out.Floor = Floor;
  Out.Radius = 2;
  Out.Cost = 75;
  Out.Settlers = 8;
  return Out;
}

entt::entity Settlement(entt::registry* Registry, int32_t Heads) {
  const entt::entity Entity = Registry->create();
  // the state hash sees only what stands somewhere
  Registry->emplace<TransformComponent>(Entity, Vec3(0.f, 0.f, 0.f),
                                        Vec3(0.f, 1.f, 0.f));
  auto& People = Registry->emplace<CityPopulationComponent>(Entity);
  People.Heads[0] = Heads;
  return Entity;
}

entt::entity Village(entt::registry* Registry, entt::entity Parent,
                     const VillageSpec& Of) {
  const entt::entity Entity = Settlement(Registry, 5);
  Registry->emplace<VillageComponent>(Entity, Parent, Of);
  return Entity;
}

// a catalogue of one village blueprint, its "village" object as given
std::string WithVillage(const std::string& Object,
                        const std::string& Archetype = "city") {
  std::string Json = R"({ "destroy_label": "DES", "blueprints": [
    { "name": "v", "label": "V", "archetype": ")" + Archetype +
                     R"(", "biomes": [ "Plains" ],
      "pick_radius": 0.01, "pick_height": 0.01, "units_per_minute": 0,
      "health": 1, "speed": 1, "range": 0, "power": 0, "mesh": "m",
      "village": )" + Object + " } ] }";
  return Json;
}

std::string Refusal(const std::string& Json) {
  std::string Why;
  CHECK_FALSE(EntityCatalogue::Parse(Json, &Why).has_value());
  return Why;
}
}  // namespace

TEST_CASE("Villages - a village holds a share of its parent's heads, and "
          "never fewer than its floor") {
  CHECK_EQ(VillageCapacity(Spec(20, 10), 500), 100);
  CHECK_EQ(VillageCapacity(Spec(20, 10), 30), 10);
  CHECK_EQ(VillageCapacity(Spec(20, 10), 0), 10);
  // rounded down, and nothing odd from a parent counted below none
  CHECK_EQ(VillageCapacity(Spec(20, 0), 99), 19);
  CHECK_EQ(VillageCapacity(Spec(20, 7), -40), 7);
  // a share past the whole is the whole
  CHECK_EQ(VillageCapacity(Spec(250, 0), 80), 80);
}

TEST_CASE("Villages - each village's capacity follows its own parent, and "
          "one whose parent is gone keeps its floor") {
  entt::registry Registry;
  const entt::entity Big = Settlement(&Registry, 400);
  const entt::entity Small = Settlement(&Registry, 100);
  const entt::entity OfBig = Village(&Registry, Big, Spec(25, 20));
  const entt::entity OfSmall = Village(&Registry, Small, Spec(25, 20));
  BindVillages(&Registry);
  CHECK_EQ(Registry.get<CityPopulationComponent>(OfBig).Capacity, 100);
  CHECK_EQ(Registry.get<CityPopulationComponent>(OfSmall).Capacity, 25);
  // a city is no village, and its capacity is its own
  CHECK_EQ(Registry.get<CityPopulationComponent>(Big).Capacity, kNoCapacity);

  // the parent grows, and the village with it
  Registry.get<CityPopulationComponent>(Small).Heads[0] = 200;
  BindVillages(&Registry);
  CHECK_EQ(Registry.get<CityPopulationComponent>(OfSmall).Capacity, 50);

  Registry.destroy(Big);
  BindVillages(&Registry);
  CHECK_EQ(Registry.get<CityPopulationComponent>(OfBig).Capacity, 20);
}

TEST_CASE("Villages - a city's villages are its own, in entity order") {
  entt::registry Registry;
  const entt::entity A = Settlement(&Registry, 100);
  const entt::entity B = Settlement(&Registry, 100);
  const entt::entity First = Village(&Registry, A, Spec(20, 10));
  Village(&Registry, B, Spec(20, 10));
  const entt::entity Second = Village(&Registry, A, Spec(20, 10));
  CHECK_EQ(VillagesOf(Registry, A),
           std::vector<entt::entity>{First, Second});
  CHECK_EQ(VillagesOf(Registry, B).size(), 1);
  CHECK(VillagesOf(Registry, First).empty());
  CHECK(VillagesOf(Registry, entt::null).empty());
}

TEST_CASE("Villages - the city a village is bound to is in the state "
          "hash") {
  entt::registry Registry;
  const entt::entity A = Settlement(&Registry, 100);
  const entt::entity B = Settlement(&Registry, 100);
  const entt::entity Bound = Village(&Registry, A, Spec(20, 10));
  const uint64_t Before = HashSimulation(Registry);
  Registry.get<VillageComponent>(Bound).Parent = B;
  CHECK_NE(HashSimulation(Registry), Before);
  Registry.get<VillageComponent>(Bound).Parent = A;
  CHECK_EQ(HashSimulation(Registry), Before);
  Registry.get<VillageComponent>(Bound).Spec.CapShare = 21;
  CHECK_NE(HashSimulation(Registry), Before);
}

TEST_CASE("Villages - a blueprint's village is read whole, and one out of "
          "range is refused") {
  std::string Why;
  const std::optional<EntityCatalogue> Catalogue = EntityCatalogue::Parse(
      WithVillage(R"({ "max_per_city": 3, "cap_share": 20, "floor": 15,
                       "radius": 2, "cost": 75, "settlers": 8 })"),
      &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  const EntityBlueprint* Read = Catalogue->Find("v");
  REQUIRE(Read != nullptr);
  REQUIRE(Read->Village.has_value());
  CHECK_EQ(*Read->Village, Spec(20, 15));

  CHECK_NE(Refusal(WithVillage(R"({ "cap_share": 20, "floor": 1 })"))
               .find("max_per_city"),
           std::string::npos);
  CHECK_NE(Refusal(WithVillage(
                       R"({ "max_per_city": 0, "cap_share": 20, "floor": 1 , "radius": 1, "cost": 1, "settlers": 1 })"))
               .find("out of range"),
           std::string::npos);
  CHECK_NE(Refusal(WithVillage(
               R"({ "max_per_city": 1, "cap_share": 101, "floor": 1 , "radius": 1, "cost": 1, "settlers": 1 })"))
               .find("0 to 100"),
           std::string::npos);
  CHECK_NE(Refusal(WithVillage(
               R"({ "max_per_city": 1, "cap_share": 10, "floor": -1 , "radius": 1, "cost": 1, "settlers": 1 })"))
               .find("floor"),
           std::string::npos);
  CHECK_NE(Refusal(WithVillage("3")).find("not an object"),
           std::string::npos);
  CHECK_NE(Refusal(WithVillage(
               R"({ "max_per_city": 1, "cap_share": 10, "floor": 1,
                    "radius": 0, "cost": 1, "settlers": 1 })"))
               .find("radius"),
           std::string::npos);
  CHECK_NE(Refusal(WithVillage(
               R"({ "max_per_city": 1, "cap_share": 10, "floor": 1,
                    "radius": 1, "cost": 1, "settlers": 0 })"))
               .find("settlers"),
           std::string::npos);
  CHECK_NE(Refusal(WithVillage(
               R"({ "max_per_city": 1, "cap_share": 10, "floor": 1 })",
               "unit"))
               .find("only a city"),
           std::string::npos);
}

TEST_CASE("Villages - a blueprint without a village is no village") {
  std::string Why;
  const std::optional<EntityCatalogue> Catalogue = EntityCatalogue::Parse(
      R"({ "destroy_label": "DES", "blueprints": [
        { "name": "c", "label": "C", "archetype": "city",
          "biomes": [ "Plains" ], "pick_radius": 0.01, "pick_height": 0.01,
          "units_per_minute": 0 } ] })",
      &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  CHECK_FALSE(Catalogue->Find("c")->Village.has_value());
}

TEST_CASE("Villages - a caravan trip between a village and its own parent is "
          "discounted, either way round, and no other trip is") {
  entt::registry Registry;
  const entt::entity City = Settlement(&Registry, 100);
  const entt::entity Other = Settlement(&Registry, 100);
  VillageSpec Discounted = Spec(20, 10);
  Discounted.TradeDiscount = 40;
  const entt::entity Hamlet = Village(&Registry, City, Discounted);
  const entt::entity Elsewhere = Village(&Registry, Other, Discounted);
  CHECK_EQ(TradeDiscount(Registry, Hamlet, City), 40);
  CHECK_EQ(TradeDiscount(Registry, City, Hamlet), 40);
  CHECK_EQ(TradeDiscount(Registry, Hamlet, Other), 0);
  CHECK_EQ(TradeDiscount(Registry, Hamlet, Elsewhere), 0);
  CHECK_EQ(TradeDiscount(Registry, City, Other), 0);
  CHECK_EQ(TradeDiscount(Registry, City, entt::null), 0);

  // and the discount is in the state hash
  entt::registry Plain;
  Village(&Plain, Settlement(&Plain, 100), Spec(20, 10));
  Village(&Plain, Settlement(&Plain, 100), Spec(20, 10));
  entt::registry Cheaper;
  Village(&Cheaper, Settlement(&Cheaper, 100), Spec(20, 10));
  Village(&Cheaper, Settlement(&Cheaper, 100), Discounted);
  CHECK_NE(HashSimulation(Plain), HashSimulation(Cheaper));
}

TEST_CASE("Villages - a trade discount is read, and one past the whole is "
          "refused") {
  const std::string Base =
      R"({ "max_per_city": 1, "cap_share": 10, "floor": 1, "radius": 1,
           "cost": 1, "settlers": 1, "trade_discount": )";
  std::string Why;
  const std::optional<EntityCatalogue> Read =
      EntityCatalogue::Parse(WithVillage(Base + "25 }"), &Why);
  REQUIRE_MESSAGE(Read.has_value(), Why);
  CHECK_EQ(Read->Find("v")->Village->TradeDiscount, 25);
  CHECK_NE(Refusal(WithVillage(Base + "101 }")).find("trade_discount"),
           std::string::npos);
  CHECK_NE(Refusal(WithVillage(Base + "-1 }")).find("trade_discount"),
           std::string::npos);
}

TEST_CASE("Villages - a village is always its parent's owner's, and so are "
          "the caravans of any settlement") {
  entt::registry Registry;
  const entt::entity City = Settlement(&Registry, 100);
  Registry.emplace<OwnershipComponent>(City, 1);
  const entt::entity Hamlet = Village(&Registry, City, Spec(20, 10));
  const entt::entity Caravan = Registry.create();
  Registry.emplace<CaravanComponent>(Caravan).Home = Hamlet;
  Registry.emplace<OwnershipComponent>(Caravan, 3);
  BindVillages(&Registry);
  CHECK_EQ(Registry.get<OwnershipComponent>(Hamlet).PlayerID, 1);
  CHECK_EQ(Registry.get<OwnershipComponent>(Caravan).PlayerID, 1);

  // the city changes hands, and its village and caravans go with it
  Registry.get<OwnershipComponent>(City).PlayerID = 2;
  BindVillages(&Registry);
  CHECK_EQ(Registry.get<OwnershipComponent>(Hamlet).PlayerID, 2);
  CHECK_EQ(Registry.get<OwnershipComponent>(Caravan).PlayerID, 2);

  // a village's own owner never sticks
  Registry.get<OwnershipComponent>(Hamlet).PlayerID = 5;
  BindVillages(&Registry);
  CHECK_EQ(Registry.get<OwnershipComponent>(Hamlet).PlayerID, 2);

  // with its parent gone, it keeps its last owner, and a caravan whose home
  // is gone keeps its own
  Registry.destroy(City);
  BindVillages(&Registry);
  CHECK_EQ(Registry.get<OwnershipComponent>(Hamlet).PlayerID, 2);
  Registry.destroy(Hamlet);
  BindVillages(&Registry);
  CHECK_EQ(Registry.get<OwnershipComponent>(Caravan).PlayerID, 2);
}

TEST_CASE("Villages - a village's building shares stay its people's and its "
          "parent's people's when the city changes hands") {
  entt::registry Registry;
  const entt::entity City = Settlement(&Registry, 100);
  Registry.emplace<OwnershipComponent>(City, 1);
  const entt::entity Hamlet = Village(&Registry, City, Spec(20, 10));
  auto& Buildings = Registry.emplace<CityBuildingsComponent>(Hamlet);
  Buildings.Owners = {{Stake{}, Stake{City, 2, 100}}};
  Registry.get<OwnershipComponent>(City).PlayerID = 2;
  BindVillages(&Registry);
  // a stake is held by a settlement's class, not by a player
  CHECK_EQ(Buildings.Owners[0][1], (Stake{City, 2, 100}));
  CHECK(Buildings.Owners[0][0].IsState());
}
