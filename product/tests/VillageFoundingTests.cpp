// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "DetachedRenderQueue.h"
#include "TestGlobe.h"
#include "TestPlayerInbox.h"
#include "engine/core/ErrorReporter.h"
#include "sim/CityBuildings.h"
#include "sim/CityComponents.h"
#include "sim/CityHousing.h"
#include "sim/CityPopulation.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/ECSHelper.h"
#include "sim/InstanceInboxEvent.h"
#include "sim/EntityBlueprints.h"
#include "sim/TransformComponent.h"
#include "sim/Treasury.h"
#include "sim/Villages.h"

// founding a village (FoundVillageCommand): from the player's selected city,
// on ground near it that suits the specialisation chosen, paid from the
// treasury, with heads moved from the city

namespace {
constexpr int kMe = 1;
constexpr int kRival = 2;
constexpr std::size_t kPeasants = 0;

// a city founding villages of "v": a camp anywhere on land, or a pit only on
// ice. two a city, within 3 tiles, for 100 and 10 heads
constexpr const char* kCatalogue = R"({
  "destroy_label": "DES", "starting_money": 1000,
  "found_without_selection": [ "city" ],
  "resources": [ { "key": "wood", "label": "Wood", "base_price": 10 },
                 { "key": "stone", "label": "Stone", "base_price": 10 } ],
  "blueprints": [
    { "name": "city", "label": "CITY", "archetype": "city",
      "biomes": [ "Desert", "Forest", "Plains", "Tundra", "Ice", "Jungle",
                  "Steppe", "Hills" ],
      "pick_radius": 0.02, "pick_height": 0.03, "units_per_minute": 0,
      "villages": "v",
      "population": { "start": 100, "seconds_per_person": 10,
                      "capacity": 500,
                      "mix": { "peasants": 80, "skilled": 20 },
                      "savings": { "peasants": 10 } },
      "zone": { "radius": 0.03, "people_per_house": 25,
                "house_mesh": "house.gltf" } },
    { "name": "v", "label": "VILLAGE", "archetype": "city",
      "biomes": [ "Desert", "Forest", "Plains", "Tundra", "Ice", "Jungle",
                  "Steppe", "Hills" ],
      "pick_radius": 0.01, "pick_height": 0.01, "units_per_minute": 0,
      "population": { "start": 10, "seconds_per_person": 10,
                      "mix": { "peasants": 100 } },
      "zone": { "radius": 0.01, "people_per_house": 25,
                "house_mesh": "house.gltf" },
      "buildings": { "rings": 0, "list": [
        { "name": "camp", "label": "Camp", "staff": { "peasants": 5 },
          "levels": 1, "cost": 100, "points": 10,
          "biomes": [ "Desert", "Forest", "Plains", "Tundra", "Ice",
                      "Jungle", "Steppe", "Hills" ],
          "per_minute": { "wood": 1 } },
        { "name": "pit", "label": "Pit", "staff": { "peasants": 5 },
          "levels": 1, "biomes": [ "Ice" ], "per_minute": { "stone": 1 } } ] },
      "village": { "max_per_city": 2, "cap_share": 20, "floor": 20,
                   "radius": 3, "cost": 100, "settlers": 10 } }
  ]
})";

EntityCatalogue Catalogue() {
  std::string Why;
  std::optional<EntityCatalogue> Read =
      EntityCatalogue::Parse(kCatalogue, &Why);
  REQUIRE_MESSAGE(Read.has_value(), Why);
  return *Read;
}

bool IsLand(BiomeType Biome) {
  return Biome != BiomeType::Ocean && Biome != BiomeType::Mountain &&
         Biome != BiomeType::Swamp;
}

Vec3 Spot(uint32_t Tile) { return TestGlobe().GetTileSurfacePosition(Tile); }

// whether a village's zone would stand on Tile clear of the sea and of City's
// zone, and not on ice
bool Clear(const entt::registry& Registry, entt::entity City, uint32_t Tile) {
  const Globe& G = TestGlobe();
  if (!IsLand(G.GetTile(Tile).GetBiome()) ||
      G.GetTile(Tile).GetBiome() == BiomeType::Ice) {
    return false;
  }
  const ZoneFit Fit = FitZone(Spot(Tile), G.GetTileSurfaceNormal(Tile),
                              ZoneRadius({0.01f, 25, ""}, 20, 20), G);
  const auto& Zone = Registry.get<CityZoneComponent>(City);
  const bool Dry = Fit.Radius >= 0.01f &&
                   (Fit.Middle - Spot(Tile)).Length() <= 0.f;
  return Dry &&
         (Zone.Middle - Fit.Middle).Length() > Zone.Radius + Fit.Radius;
}

// a city of mine, selected, with a site for a village within reach, another
// within reach, and a land tile out of reach
struct VillageWorld {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, {&NoRenderer.Queue, &TestGlobe()}};
  entt::entity City = entt::null;
  uint32_t Site = InvalidTileID;
  uint32_t Second = InvalidTileID;
  uint32_t Far = InvalidTileID;

  VillageWorld() {
    Factory.SetCatalogue(Catalogue());
    const Globe& G = TestGlobe();
    for (uint32_t Tile = 0; Tile < G.GetTileCount() && Far == InvalidTileID;
         ++Tile) {
      const BiomeType Biome = G.GetTile(Tile).GetBiome();
      if (!IsLand(Biome)) continue;
      SpawnBlueprintCommand Found("city", "n", "e", Spot(Tile),
                                  G.GetTileSurfaceNormal(Tile), Biome, kMe);
      Found.Name = "Sargot";
      City = Factory.SpawnFromBlueprint(Found);
      REQUIRE(Registry.valid(City));
      const std::vector<uint32_t> Near = TilesAround(G, Tile, 3);
      Site = Second = Far = InvalidTileID;
      for (const uint32_t Each : Near) {
        if (!Clear(Registry, City, Each)) continue;
        if (Site == InvalidTileID) {
          Site = Each;
        } else if ((Spot(Each) - Spot(Site)).Length() > 0.05f) {
          Second = Each;
          break;
        }
      }
      for (const uint32_t Each : TilesAround(G, Tile, 5)) {
        if (Second != InvalidTileID && Clear(Registry, City, Each) &&
            std::find(Near.begin(), Near.end(), Each) == Near.end()) {
          Far = Each;
          break;
        }
      }
      if (Far == InvalidTileID) Registry.destroy(City);
    }
    REQUIRE(Far != InvalidTileID);
    Registry.emplace<SelectedComponent>(City, kMe);
  }

  void Found(uint32_t Tile, const std::string& Specialisation = "camp",
             int Player = kMe) {
    Factory.Apply(FoundVillageCommand(Player, Spot(Tile), Specialisation));
  }
  std::vector<entt::entity> Villages() const {
    return VillagesOf(Registry, City);
  }
  CityPopulationComponent& People(entt::entity Of) {
    return Registry.get<CityPopulationComponent>(Of);
  }
  // nothing founded, nothing paid, no one moved
  void Refused() {
    CHECK(Villages().empty());
    CHECK_EQ(MoneyOf(Registry, kMe), 1000);
    CHECK_EQ(People(City).Heads[kPeasants], 80);
  }
};
}  // namespace

TEST_CASE("FoundVillageCommand - the selected city founds a village near it, "
          "paid from the treasury, settled from its own people") {
  VillageWorld World;
  const int64_t Saved = World.People(World.City).Savings[kPeasants];
  World.Found(World.Site);
  REQUIRE_EQ(World.Villages().size(), 1u);
  const entt::entity Village = World.Villages()[0];
  const auto& Bound = World.Registry.get<VillageComponent>(Village);
  CHECK_EQ(Bound.Parent, World.City);
  CHECK_EQ(Bound.Spec.Settlers, 10);
  CHECK_EQ(MoneyOf(World.Registry, kMe), 900);
  CHECK_EQ(World.Registry.get<OwnershipComponent>(Village).PlayerID, kMe);
  CHECK_EQ(World.Registry.get<CityNameComponent>(Village).Name,
           "Sargot Camp");

  // ten peasants moved, each with its share of its class's savings
  CHECK_EQ(World.People(World.City).Heads[kPeasants], 70);
  CHECK_EQ(World.People(Village).Heads[kPeasants], 10);
  CHECK_EQ(World.People(Village).Total(), 10);
  CHECK_EQ(World.People(Village).Savings[kPeasants], Saved / 80 * 10);
  CHECK_EQ(World.People(World.City).Savings[kPeasants],
           Saved - Saved / 80 * 10);
  // a fifth of its parent's 90, but never below its floor of 20
  CHECK_EQ(World.People(Village).Capacity, 20);

  // its one building, the specialisation chosen, at a level
  const auto& Buildings = World.Registry.get<CityBuildingsComponent>(Village);
  REQUIRE_EQ(Buildings.Buildings.size(), 1u);
  CHECK_EQ(Buildings.Buildings[0].Name, "camp");
  CHECK_EQ(Buildings.Levels[0], 1);
}

TEST_CASE("FoundVillageCommand - a city founds no more villages than it may") {
  VillageWorld World;
  World.Found(World.Site);
  World.Found(World.Second);
  REQUIRE_EQ(World.Villages().size(), 2u);
  CHECK_EQ(MoneyOf(World.Registry, kMe), 800);
  World.Found(World.Far);
  CHECK_EQ(World.Villages().size(), 2u);
  CHECK_EQ(MoneyOf(World.Registry, kMe), 800);
}

TEST_CASE("FoundVillageCommand - nothing is founded on ground the "
          "specialisation can't stand on, the sea, too far, or another "
          "settlement") {
  VillageWorld World;
  World.Found(World.Site, "pit");
  World.Refused();
  World.Found(World.Site, "quarry");
  World.Refused();
  World.Found(World.Far);
  World.Refused();
  // on the city itself
  const uint32_t Own = TestGlobe().FindTileAt(
      World.Registry.get<TransformComponent>(World.City).Position -
      TestGlobe().GetCenter());
  World.Found(Own);
  World.Refused();
  const Globe& G = TestGlobe();
  for (uint32_t Tile = 0; Tile < G.GetTileCount(); ++Tile) {
    if (G.GetTile(Tile).GetBiome() != BiomeType::Ocean) continue;
    World.Found(Tile);
    break;
  }
  World.Refused();
  // and not on top of another village
  World.Found(World.Site);
  REQUIRE_EQ(World.Villages().size(), 1u);
  World.Found(World.Site);
  CHECK_EQ(World.Villages().size(), 1u);
}

TEST_CASE("FoundVillageCommand - nothing is founded by a player who can't "
          "afford it, doesn't own the city or has none selected, or from a "
          "city without the heads to spare") {
  VillageWorld Poor;
  SetStartingMoney(&Poor.Registry, 50);
  Poor.Found(Poor.Site);
  CHECK(Poor.Villages().empty());
  CHECK_EQ(MoneyOf(Poor.Registry, kMe), 50);

  VillageWorld Foreign;
  Foreign.Found(Foreign.Site, "camp", kRival);
  Foreign.Refused();
  Foreign.Registry.get<OwnershipComponent>(Foreign.City).PlayerID = kRival;
  Foreign.Found(Foreign.Site);
  CHECK(Foreign.Villages().empty());

  VillageWorld Nobody;
  Nobody.Registry.remove<SelectedComponent>(Nobody.City);
  Nobody.Found(Nobody.Site);
  Nobody.Refused();

  VillageWorld Empty;
  Empty.People(Empty.City).Heads[kPeasants] = 9;
  Empty.Found(Empty.Site);
  CHECK(Empty.Villages().empty());
  CHECK_EQ(MoneyOf(Empty.Registry, kMe), 1000);
  CHECK_EQ(Empty.People(Empty.City).Heads[kPeasants], 9);
}

TEST_CASE("Wheel options - a selected city of the player's that may found "
          "a village offers VILLAGE, with every specialisation and its "
          "ground") {
  VillageWorld World;
  const auto Village = [&World](int Player) {
    const std::vector<WheelOption> Options =
        World.Factory.WheelOptionsFor(Player);
    const auto Found = std::find_if(
        Options.begin(), Options.end(), [](const WheelOption& Option) {
          return Option.Kind == WheelActionKind::Village;
        });
    return Found == Options.end() ? std::optional<WheelOption>()
                                  : std::optional<WheelOption>(*Found);
  };
  const std::optional<WheelOption> Offered = Village(kMe);
  REQUIRE(Offered.has_value());
  CHECK_EQ(Offered->Label, "VILLAGE");
  CHECK_EQ(Offered->Cost, 100);
  REQUIRE_EQ(Offered->Choices.size(), 2u);
  CHECK_EQ(Offered->Choices[0].Name, "camp");
  CHECK_EQ(Offered->Choices[1].Label, "Pit");
  CHECK(Offered->Choices[1].Biomes == std::vector<BiomeType>{BiomeType::Ice});
  CHECK_FALSE(Village(kRival).has_value());

  // a city with all its villages offers none
  World.Found(World.Site);
  World.Found(World.Second);
  CHECK_FALSE(Village(kMe).has_value());
}

TEST_CASE("Catalogue - a city founds villages only from a village blueprint "
          "with buildings, and the game's own city does") {
  std::string Why;
  std::string NoVillage = kCatalogue;
  NoVillage.replace(NoVillage.find("\"villages\": \"v\""), 15,
                    "\"villages\": \"x\"");
  CHECK_FALSE(EntityCatalogue::Parse(NoVillage, &Why).has_value());
  CHECK_NE(Why.find("no village"), std::string::npos);

  // a city may keep its distance from others, or not, but not by any number
  const auto Spaced = [](const std::string& Tiles) {
    std::string Text = kCatalogue;
    return Text.replace(Text.find("\"villages\": \"v\""), 15,
                        "\"city_spacing\": " + Tiles);
  };
  CHECK_EQ(Catalogue().Find("city")->CitySpacing, 0);
  const auto Read = EntityCatalogue::Parse(Spaced("7"), &Why);
  REQUIRE_MESSAGE(Read.has_value(), Why);
  CHECK_EQ(Read->Find("city")->CitySpacing, 7);
  for (const std::string Bad : {"-1", "1001", "\"far\""}) {
    CHECK_FALSE(EntityCatalogue::Parse(Spaced(Bad), &Why).has_value());
    CHECK_NE(Why.find("city_spacing"), std::string::npos);
  }

  const std::optional<EntityCatalogue> Real =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Real.has_value(), Why);
  const EntityBlueprint* City = Real->Find("city");
  REQUIRE(City != nullptr);
  const EntityBlueprint* Village = Real->Find(City->Villages);
  REQUIRE(Village != nullptr);
  REQUIRE(Village->Village.has_value());
  // villages hold peasants only, and each specialisation says where it stands
  // and employs only them
  CHECK_EQ(Village->Population.Mix[kPeasants], 100);
  for (const BuildingSpec& Building : Village->Buildings.Buildings) {
    CAPTURE(Building.Name);
    CHECK_FALSE(Building.Biomes.empty());
    CHECK_EQ(Building.StaffPerLevel(), Building.Staff[kPeasants]);
    CHECK_LE(Building.StaffPerLevel(), Village->Village->Settlers);
  }
}

TEST_CASE("Village problems - a village short of a basic good or at its cap "
          "is a problem of its city's, each village a line of its own") {
  VillageWorld World;
  World.Found(World.Site);
  World.Found(World.Second, "camp");
  REQUIRE_EQ(World.Villages().size(), 2u);
  CHECK(VillageProblems(World.Registry, World.City).empty());

  auto& First = World.People(World.Villages()[0]);
  auto& Second = World.People(World.Villages()[1]);
  First.Met[kPeasants] = kWholeShare / 2;
  First.Lacking[kPeasants] = 1;
  Second.Met[kPeasants] = kWholeShare / 4;
  Second.Lacking[kPeasants] = 1;
  Second.Capacity = Second.Total();
  using P = CityProblem;
  using K = ProblemKind;
  const std::vector<CityProblem> Villages =
      VillageProblems(World.Registry, World.City);
  CHECK_EQ(Villages, std::vector<CityProblem>{{K::VillageShort, 0, 1, 50},
                                              {K::VillageShort, 1, 1, 25},
                                              {K::VillageFull, 1, kNoGood,
                                               Second.Capacity}});
  // after the city's own, and before its unemployed, two villages short of
  // the same good two lines
  CityBuildingsComponent Buildings;
  CityPopulationComponent People;
  CityStockComponent Stock;
  People.Capacity = 10;
  People.Heads[kPeasants] = 10;
  std::vector<CityProblem> Found =
      FindProblems(Buildings, People, Stock, Villages);
  CHECK_EQ(Found, std::vector<CityProblem>{{K::HousingFull},
                                           {K::VillageShort, 0, 1, 50},
                                           {K::VillageShort, 1, 1, 25}});
  // a village has no villages
  CHECK(VillageProblems(World.Registry, World.Villages()[0]).empty());
}

TEST_CASE("Village problems - the tab of a city names its villages' problems "
          "and counts its villages, and a village's names its parent") {
  VillageWorld World;
  TestPlayerInbox Inbox;
  Inbox.RegisterWith(&World.Factory, kMe);
  World.Factory.SendCityBuildings();
  std::vector<CityBuildingsEvent> Sent = Inbox.TakeBuildings();
  REQUIRE_EQ(Sent.size(), 1u);
  CHECK_EQ(Sent[0].Villages, 0);
  CHECK_EQ(Sent[0].MaxVillages, 2);
  CHECK(Sent[0].Parent.empty());

  World.Found(World.Site);
  const entt::entity Village = World.Villages()[0];
  World.People(Village).Capacity = World.People(Village).Total();
  World.Factory.SendCityBuildings();
  Sent = Inbox.TakeBuildings();
  REQUIRE_EQ(Sent.size(), 1u);
  CHECK_EQ(Sent[0].Villages, 1);
  const auto Full = std::find_if(
      Sent[0].Problems.begin(), Sent[0].Problems.end(),
      [](const ProblemReport& P) {
        return P.Kind == ProblemKind::VillageFull;
      });
  REQUIRE(Full != Sent[0].Problems.end());
  CHECK_EQ(Full->Subject, "Sargot Camp");

  World.Registry.remove<SelectedComponent>(World.City);
  World.Registry.emplace<SelectedComponent>(Village, kMe);
  World.Factory.SendCityBuildings();
  Sent = Inbox.TakeBuildings();
  REQUIRE_EQ(Sent.size(), 1u);
  CHECK_EQ(Sent[0].Parent, "Sargot");
  CHECK_EQ(Sent[0].MaxVillages, 0);
}

TEST_CASE("Village banner - the game's villages have a banner that hides "
          "when the camera is far, and its cities one that doesn't") {
  std::string Why;
  const std::optional<EntityCatalogue> Real =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Real.has_value(), Why);
  const EntityBlueprint* City = Real->Find("city");
  REQUIRE(City != nullptr);
  const EntityBlueprint* Village = Real->Find(City->Villages);
  REQUIRE(Village != nullptr);
  REQUIRE(Village->Banner.has_value());
  REQUIRE(City->Banner.has_value());
  const BannerTier& Small = Village->Banner->Tier;
  const BannerTier& Large = City->Banner->Tier;
  CHECK(Small.Hides());
  CHECK_FALSE(Large.Hides());
  // smaller than a city's close up, and gone while a city's still shows
  CHECK_LT(BannerScale(Small, 1.f), BannerScale(Large, 1.f));
  CHECK_EQ(BannerScale(Small, Small.HideFrom), 0.f);
  CHECK_GT(BannerScale(Large, Small.HideFrom), 0.f);
  // and a caravan's stays as it was
  const EntityBlueprint* Unit = Real->Find("unit");
  REQUIRE(Unit != nullptr);
  REQUIRE(Unit->Banner.has_value());
  CHECK_NE(Unit->Banner->Tier, Small);
}
