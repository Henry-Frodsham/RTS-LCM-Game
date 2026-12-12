// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "TestResources.h"
#include "net/CommandCodec.h"
#include "sim/CityBuildings.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/Treasury.h"

// one market per player: their cities' prices set together, their stock
// shared by what each city wants, their surplus sold once, and nobles and
// wealthy working as traders who raise what it sells for

namespace {
constexpr auto kUnskilled = static_cast<std::size_t>(SocialClass::Unskilled);
constexpr auto kNoble = static_cast<std::size_t>(SocialClass::Noble);
constexpr auto kWealthy = static_cast<std::size_t>(SocialClass::Wealthy);
constexpr int32_t kOwner = 7;
constexpr int32_t kNoOwner = -1;

// a placed city of Unskilled heads, each wanting Needs a minute, owned by
// Owner (or no one, for kNoOwner), with Stone in stock
entt::entity City(entt::registry* Registry, int32_t Owner, int32_t Unskilled,
                  const ResourceCounts& Needs, int32_t Stone = 0) {
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Vec3::UnitY(), Vec3::UnitY());
  if (Owner != kNoOwner) {
    Registry->emplace<OwnershipComponent>(Entity, Owner);
  }
  CityPopulationComponent People;
  People.Heads[kUnskilled] = Unskilled;
  for (ResourceCounts& Class : People.Needs) Class = Rates();
  People.Needs[kUnskilled] = Needs;
  Registry->emplace<CityPopulationComponent>(Entity, People);
  CityStockComponent Stock = StartingStock(TestGoods());
  Stock.Stock[kStone] = Stone;
  Registry->emplace<CityStockComponent>(Entity, Stock);
  Registry->emplace<CityBuildingsComponent>(Entity, StartingBuildings({}, {}));
  return Entity;
}

int32_t StoneIn(const entt::registry& Registry, entt::entity City) {
  return Registry.get<CityStockComponent>(City).Stock[kStone];
}

// a catalogue with TestGoods and a town whose population has Extra
// (JSON), or the reason it was refused
std::optional<EntityCatalogue> CatalogueWith(const std::string& Extra,
                                             std::string* Why) {
  return EntityCatalogue::Parse(
      R"({ "destroy_label": "DES", )" + TestGoodsJson() + R"(
    "found_without_selection": [ "town" ],
    "blueprints": [ { "name": "town", "label": "TOWN", "archetype": "city",
      "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
      "units_per_minute": 0, "population": { "start": 10,
      "seconds_per_person": 10, "mix": { "unskilled": 100 } )" +
          Extra + " } } ] }",
      Why);
}

bool RefusedSaying(const std::string& Extra, const char* Part) {
  std::string Why;
  if (CatalogueWith(Extra, &Why).has_value()) return false;
  const bool Found = Why.find(Part) != std::string::npos;
  if (!Found) MESSAGE(Why);
  return Found;
}
}  // namespace

// ------------------------------------------------------------ pooling

TEST_CASE("Player market - a player's cities share one price for each good, "
          "set by all their supply, demand and stock together") {
  entt::registry Registry;
  // a stone a minute wanted between them, and 30 held: 3 a minute offered
  // against 1 wanted is a third of stone's base of 10
  const entt::entity Quarry = City(&Registry, kOwner, 0, Rates(), 30);
  const entt::entity Town = City(&Registry, kOwner, 2, Rates({{kStone, 50}}));
  WorkBuildings(&Registry);
  CHECK_EQ(Registry.get<CityStockComponent>(Quarry).Prices[kStone], 3);
  CHECK_EQ(Registry.get<CityStockComponent>(Town).Prices[kStone], 3);
  // each city's own supply and demand stay its own
  CHECK_EQ(Registry.get<CityStockComponent>(Quarry).Demand[kStone], 0);
  CHECK_EQ(Registry.get<CityStockComponent>(Town).Demand[kStone], 100);
}

TEST_CASE("Player market - stock goes to the cities that want it, the "
          "surplus is sold once, and a city that wants none keeps none") {
  entt::registry Registry;
  const entt::entity Quarry = City(&Registry, kOwner, 0, Rates(), 30);
  const entt::entity Town = City(&Registry, kOwner, 2, Rates({{kStone, 50}}));
  WorkBuildings(&Registry);
  // ten minutes of the town's stone kept, there; 20 sold at 3
  CHECK_EQ(StoneIn(Registry, Town), 10);
  CHECK_EQ(StoneIn(Registry, Quarry), 0);
  CHECK_EQ(MoneyOf(Registry, kOwner), 60);
}

TEST_CASE("Player market - a shortage is shared by what each city wants, "
          "and none is lost to rounding") {
  entt::registry Registry;
  // 1 and 3 stone a minute wanted, 8 held: a quarter and three quarters
  const entt::entity Small =
      City(&Registry, kOwner, 1, Rates({{kStone, 100}}), 8);
  const entt::entity Large = City(&Registry, kOwner, 3, Rates({{kStone, 100}}));
  WorkBuildings(&Registry);
  CHECK_EQ(StoneIn(Registry, Small), 2);
  CHECK_EQ(StoneIn(Registry, Large), 6);
  CHECK_EQ(MoneyOf(Registry, kOwner), 0);

  // 7 doesn't share out whole: 1.75 and 5.25, the unit left over to one
  entt::registry Odd;
  const entt::entity A = City(&Odd, kOwner, 1, Rates({{kStone, 100}}), 7);
  const entt::entity B = City(&Odd, kOwner, 3, Rates({{kStone, 100}}));
  WorkBuildings(&Odd);
  CHECK_EQ(StoneIn(Odd, A) + StoneIn(Odd, B), 7);
  CHECK_GE(StoneIn(Odd, A), 1);
  CHECK_LE(StoneIn(Odd, A), 2);
  CHECK_GE(StoneIn(Odd, B), 5);
  CHECK_LE(StoneIn(Odd, B), 6);
}

TEST_CASE("Player market - different players' cities, and cities with no "
          "owner, trade apart, and a city with no owner sells nothing") {
  entt::registry Registry;
  const entt::entity Mine = City(&Registry, kOwner, 0, Rates(), 30);
  const entt::entity Theirs =
      City(&Registry, kOwner + 1, 2, Rates({{kStone, 50}}));
  const entt::entity Nobodys = City(&Registry, kNoOwner, 0, Rates(), 30);
  const entt::entity Wanting =
      City(&Registry, kNoOwner, 2, Rates({{kStone, 50}}));
  WorkBuildings(&Registry);
  // nobody of mine wants stone: all of it sold, at a quarter of its base
  CHECK_EQ(StoneIn(Registry, Mine), 0);
  CHECK_EQ(MoneyOf(Registry, kOwner), 30 * 2);
  CHECK_EQ(StoneIn(Registry, Theirs), 0);
  CHECK_EQ(MoneyOf(Registry, kOwner + 1), 0);
  // nor shared between ownerless cities
  CHECK_EQ(StoneIn(Registry, Nobodys), 30);
  CHECK_EQ(StoneIn(Registry, Wanting), 0);
}

TEST_CASE("Player market - a city whose goods differ from its player's "
          "others trades alone") {
  entt::registry Registry;
  const entt::entity Town = City(&Registry, kOwner, 2, Rates({{kStone, 50}}));
  const entt::entity Odd = City(&Registry, kOwner, 0, Rates(), 30);
  CityStockComponent& Stock = Registry.get<CityStockComponent>(Odd);
  Stock.Goods[kStone].BasePrice = 20;
  WorkBuildings(&Registry);
  CHECK_EQ(StoneIn(Registry, Town), 0);
  // its 30 stone sold at a quarter of its own base
  CHECK_EQ(StoneIn(Registry, Odd), 0);
  CHECK_EQ(MoneyOf(Registry, kOwner), 30 * 5);
}

TEST_CASE("Player market - two simulations trade alike") {
  entt::registry A;
  entt::registry B;
  for (entt::registry* World : {&A, &B}) {
    City(World, kOwner, 1, Rates({{kStone, 100}}), 7);
    City(World, kOwner, 3, Rates({{kStone, 100}}), 50);
    City(World, kOwner + 1, 5, Rates({{kStone, 30}}), 9);
  }
  for (int i = 0; i < 600; ++i) {
    WorkBuildings(&A);
    WorkBuildings(&B);
  }
  CHECK_EQ(HashSimulation(A), HashSimulation(B));
}

// ------------------------------------------------------ starting stock

TEST_CASE("Starting stock - a city starts with some of every good, no more "
          "than it can store, and keeps that much back") {
  CityStockComponent Stock = StartingStock(TestGoods(), 200, 50);
  CHECK_EQ(Stock.Stock, ResourceCounts(TestGoods().size(), 50));
  CHECK_EQ(Stock.Reserve, 50);
  Stock = StartingStock(TestGoods(), 10, 50);
  CHECK_EQ(Stock.Stock, ResourceCounts(TestGoods().size(), 10));
  CHECK_EQ(Stock.Reserve, 10);
  Stock = StartingStock(TestGoods(), 200, -5);
  CHECK_EQ(Stock.Stock, ResourceCounts(TestGoods().size(), 0));
  CHECK_EQ(Stock.Reserve, 0);
  CHECK_EQ(StartingStock(TestGoods()).Reserve, 0);
}

TEST_CASE("Starting stock - a market sells nothing it keeps back, however "
          "little is wanted, and only what is beyond it") {
  entt::registry Registry;
  const entt::entity Quarry = City(&Registry, kOwner, 0, Rates(), 50);
  Registry.get<CityStockComponent>(Quarry).Reserve = 50;
  WorkBuildings(&Registry);
  CHECK_EQ(StoneIn(Registry, Quarry), 50);
  CHECK_EQ(MoneyOf(Registry, kOwner), 0);

  // 30 beyond it, at a quarter of stone's base
  Registry.get<CityStockComponent>(Quarry).Stock[kStone] = 80;
  WorkBuildings(&Registry);
  CHECK_EQ(StoneIn(Registry, Quarry), 50);
  CHECK_EQ(MoneyOf(Registry, kOwner), 30 * 2);
}

TEST_CASE("Starting stock - a market keeps whichever is more, ten minutes "
          "of what it wants or what it keeps back") {
  // 5 stone a minute wanted keeps 50; 80 held is 8 offered: 6 a stone
  for (const auto [Reserve, Sold] : {std::pair{20, 30}, std::pair{70, 10}}) {
    entt::registry Registry;
    const entt::entity Town =
        City(&Registry, kOwner, 10, Rates({{kStone, 50}}), 80);
    Registry.get<CityStockComponent>(Town).Reserve = Reserve;
    WorkBuildings(&Registry);
    CHECK_EQ(StoneIn(Registry, Town), 80 - Sold);
    CHECK_EQ(MoneyOf(Registry, kOwner), Sold * 6);
  }
}

TEST_CASE("Starting stock - what nothing wants is shared by what each city "
          "keeps back") {
  entt::registry Registry;
  const entt::entity Full = City(&Registry, kOwner, 0, Rates(), 100);
  const entt::entity Empty = City(&Registry, kOwner, 0, Rates());
  Registry.get<CityStockComponent>(Full).Reserve = 50;
  Registry.get<CityStockComponent>(Empty).Reserve = 50;
  WorkBuildings(&Registry);
  CHECK_EQ(StoneIn(Registry, Full), 50);
  CHECK_EQ(StoneIn(Registry, Empty), 50);
  CHECK_EQ(MoneyOf(Registry, kOwner), 0);
}

TEST_CASE("Starting stock - a blueprint's starting stock is read, none "
          "without it, and refused beyond its storage or below none") {
  std::string Why;
  const std::optional<EntityCatalogue> Read =
      CatalogueWith(R"(}, "storage": 60, "starting_stock": 50, "x": {)",
                    &Why);
  REQUIRE_MESSAGE(Read.has_value(), Why);
  CHECK_EQ(Read->Find("town")->StartingStock, 50);
  const std::optional<EntityCatalogue> Bare = CatalogueWith("", &Why);
  REQUIRE_MESSAGE(Bare.has_value(), Why);
  CHECK_EQ(Bare->Find("town")->StartingStock, 0);
  CHECK(RefusedSaying(R"(}, "starting_stock": -1, "x": {)",
                      "starting_stock"));
  CHECK(RefusedSaying(R"(}, "storage": 10, "starting_stock": 11, "x": {)",
                      "starting_stock"));
}

TEST_CASE("Starting stock - a city's starting stock goes over the wire, and "
          "the game's cities start with 50 of each good") {
  SpawnCityCommand Town("n", "", "e", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
                        {BiomeType::Plains}, 30, 2);
  Town.StartingStock = 50;
  std::vector<uint8_t> Wire;
  CommandCodec::Encode(QueuedCommand{1, 2, 0, Town}, &Wire);
  size_t Offset = 0;
  const std::optional<QueuedCommand> Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  CHECK_EQ(std::get<SpawnCityCommand>(Got->Command).StartingStock, 50);

  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  CHECK_EQ(Game->Find("city")->StartingStock, 50);
}

// ------------------------------------------------------------ traders

TEST_CASE("Traders - each head of a trading class raises what its player's "
          "surplus sells for, across all their cities") {
  entt::registry Registry;
  const entt::entity Quarry = City(&Registry, kOwner, 0, Rates(), 30);
  City(&Registry, kOwner, 2, Rates({{kStone, 50}}));
  // 10 nobles at 1% each: 20 stone at 3 sells for 66
  auto& People = Registry.get<CityPopulationComponent>(Quarry);
  People.Heads[kNoble] = 10;
  People.Trade[kNoble] = 100;
  WorkBuildings(&Registry);
  CHECK_EQ(MoneyOf(Registry, kOwner), 66);
}

TEST_CASE("Traders - their raise stops at half as much again, and a class "
          "without a trade raises nothing") {
  entt::registry Registry;
  const entt::entity Quarry = City(&Registry, kOwner, 0, Rates(), 30);
  City(&Registry, kOwner, 2, Rates({{kStone, 50}}));
  auto& People = Registry.get<CityPopulationComponent>(Quarry);
  People.Heads[kNoble] = 1000;
  People.Trade[kNoble] = 100;
  People.Heads[kWealthy] = 1000;
  WorkBuildings(&Registry);
  CHECK_EQ(MoneyOf(Registry, kOwner), 90);
}

TEST_CASE("Traders - every head of a trading class is employed, and pays "
          "its class's taxes") {
  entt::registry Registry;
  const entt::entity Town = City(&Registry, kOwner, 0, Rates());
  auto& People = Registry.get<CityPopulationComponent>(Town);
  People.Heads[kNoble] = 3;
  People.Heads[kWealthy] = 2;
  People.Trade[kNoble] = 10;
  People.Taxes[kNoble] = 100;
  People.Taxes[kWealthy] = 100;
  WorkBuildings(&Registry);
  const CityBuildingsComponent& Buildings =
      Registry.get<CityBuildingsComponent>(Town);
  CHECK_EQ(Buildings.Idle[kNoble], 0);
  CHECK_EQ(Buildings.Idle[kWealthy], 2);
  CHECK_EQ(Registry.get<CityStockComponent>(Town).Taxes, 300);
}

// --------------------------------------------------------- the blueprint

TEST_CASE("Traders - a blueprint's trade is read by class to the hundredth "
          "of a percent, and none without it") {
  std::string Why;
  const std::optional<EntityCatalogue> Read =
      CatalogueWith(R"(, "trade": { "noble": 0.4, "wealthy": 0.25 })", &Why);
  REQUIRE_MESSAGE(Read.has_value(), Why);
  const ClassCounts& Trade = Read->Find("town")->Population.Trade;
  CHECK_EQ(Trade[kNoble], 40);
  CHECK_EQ(Trade[kWealthy], 25);
  CHECK_EQ(Trade[kUnskilled], 0);

  const std::optional<EntityCatalogue> Bare = CatalogueWith("", &Why);
  REQUIRE_MESSAGE(Bare.has_value(), Why);
  CHECK_EQ(Bare->Find("town")->Population.Trade, ClassCounts{});
}

TEST_CASE("Traders - a blueprint's trade is refused when it can't be used") {
  CHECK(RefusedSaying(R"(, "trade": 3)", "not an object"));
  CHECK(RefusedSaying(R"(, "trade": { "serf": 1 })", "serf"));
  CHECK(RefusedSaying(R"(, "trade": { "noble": -1 })", "out of range"));
  CHECK(RefusedSaying(R"(, "trade": { "noble": "lots" })", "wrong type"));
}

TEST_CASE("Traders - the game's nobles and wealthy trade and pay taxes, and "
          "no working class trades") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const PopulationSpec& People = Game->Find("city")->Population;
  for (const std::size_t Class : {kNoble, kWealthy}) {
    CHECK_GT(People.Trade[Class], 0);
    CHECK_GT(People.Taxes[Class], 0);
  }
  CHECK_EQ(People.Trade[kUnskilled], 0);
}

TEST_CASE("Traders - a city's trade goes over the wire with its command") {
  SpawnCityCommand Town("n", "", "e", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
                        {BiomeType::Plains}, 30, 2);
  Town.Population.Trade[kNoble] = 40;
  Town.Population.Trade[kWealthy] = 7;
  std::vector<uint8_t> Wire;
  CommandCodec::Encode(QueuedCommand{1, 2, 0, Town}, &Wire);
  size_t Offset = 0;
  const std::optional<QueuedCommand> Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  CHECK_EQ(std::get<SpawnCityCommand>(Got->Command).Population.Trade,
           Town.Population.Trade);
}
