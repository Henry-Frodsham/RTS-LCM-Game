// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <utility>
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

// a market for each city: its prices set by its own supply, demand and
// stock, and its surplus let go, its makers paid already

namespace {
constexpr auto kPeasants = static_cast<std::size_t>(SocialClass::Peasants);
constexpr int32_t kOwner = 7;
constexpr int32_t kNoOwner = -1;

// a placed city of Peasants heads, each wanting Needs a minute, owned by
// Owner (or no one, for kNoOwner), with Stone in stock
entt::entity City(entt::registry* Registry, int32_t Owner, int32_t Peasants,
                  const ResourceCounts& Needs, int32_t Stone = 0) {
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Vec3::UnitY(), Vec3::UnitY());
  if (Owner != kNoOwner) {
    Registry->emplace<OwnershipComponent>(Entity, Owner);
  }
  CityPopulationComponent People;
  People.Heads[kPeasants] = Peasants;
  People.Savings.fill(kRich);
  People.Needs[kPeasants] = Basic(Needs);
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

// City's stone price once it has settled, prices drifting a step a turn,
// with each of Held kept holding its stone as it started, turn after turn
int32_t SettledPrice(
    entt::registry* Registry, entt::entity City,
    const std::vector<std::pair<entt::entity, int32_t>>& Held) {
  for (int32_t Turn = 0; Turn < 400; ++Turn) {
    for (const auto& [Holder, Stone] : Held) {
      Registry->get<CityStockComponent>(Holder).Stock[kStone] = Stone;
    }
    WorkBuildings(Registry);
  }
  return Registry->get<CityStockComponent>(City).Prices[kStone];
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
      "seconds_per_person": 10, "mix": { "peasants": 100 } )" +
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

// ------------------------------------------------------- local markets

TEST_CASE("Local market - each city prices its goods alone, though one "
          "player owns both") {
  entt::registry Registry;
  // 30 stone held and none wanted, against a stone a minute wanted and none
  // held: the least and the most of stone's base of 10
  const entt::entity Quarry = City(&Registry, kOwner, 0, Rates(), 30);
  const entt::entity Town = City(&Registry, kOwner, 2, Rates({{kStone, 50}}));
  WorkBuildings(&Registry);
  // a step of the way there a turn
  CHECK_EQ(Registry.get<CityStockComponent>(Quarry).Prices[kStone], 9);
  CHECK_GT(Registry.get<CityStockComponent>(Town).Prices[kStone], 10);
  CHECK_EQ(Registry.get<CityStockComponent>(Quarry).Demand[kStone], 0);
  CHECK_EQ(Registry.get<CityStockComponent>(Town).Demand[kStone], 100);
  CHECK_EQ(SettledPrice(&Registry, Quarry, {{Quarry, 30}, {Town, 0}}), 2);
  CHECK_EQ(Registry.get<CityStockComponent>(Town).Prices[kStone], 40);
}

TEST_CASE("Local market - no stock moves between cities, and an owned "
          "city's surplus goes, paying no one") {
  entt::registry Registry;
  const entt::entity Quarry = City(&Registry, kOwner, 0, Rates(), 30);
  const entt::entity Town =
      City(&Registry, kOwner, 2, Rates({{kStone, 50}}), 30);
  const entt::entity Wanting =
      City(&Registry, kOwner, 2, Rates({{kStone, 50}}));
  WorkBuildings(&Registry);
  // nothing wants the quarry's stone; ten minutes of the town's kept
  CHECK_EQ(StoneIn(Registry, Quarry), 0);
  CHECK_EQ(StoneIn(Registry, Town), 10);
  CHECK_EQ(StoneIn(Registry, Wanting), 0);
  CHECK_EQ(MoneyOf(Registry, kOwner), 0);
}

TEST_CASE("Local market - a city with no owner lets nothing go but what it "
          "can't store") {
  entt::registry Registry;
  const entt::entity Nobodys = City(&Registry, kNoOwner, 0, Rates(), 30);
  const entt::entity Small = City(&Registry, kNoOwner, 0, Rates(), 30);
  Registry.get<CityStockComponent>(Small).Storage = 20;
  WorkBuildings(&Registry);
  CHECK_EQ(StoneIn(Registry, Nobodys), 30);
  CHECK_EQ(StoneIn(Registry, Small), 20);
}

TEST_CASE("Local market - only the cities due trade, and a city with no "
          "goods trades nothing") {
  entt::registry Registry;
  const entt::entity Due = City(&Registry, kOwner, 0, Rates(), 30);
  const entt::entity Waiting = City(&Registry, kOwner, 0, Rates(), 30);
  const entt::entity Empty = City(&Registry, kOwner, 0, Rates());
  Registry.get<CityStockComponent>(Empty) = CityStockComponent{};
  const std::vector<entt::entity> Turn{Due, Empty};
  TradeMarkets(&Registry, &Turn);
  CHECK_EQ(StoneIn(Registry, Due), 0);
  CHECK_EQ(Registry.get<CityStockComponent>(Due).Prices[kStone], 9);
  CHECK_EQ(StoneIn(Registry, Waiting), 30);
  CHECK_EQ(Registry.get<CityStockComponent>(Waiting).Prices[kStone], 10);
  CHECK(Registry.get<CityStockComponent>(Empty).Stock.empty());
}

TEST_CASE("Local market - two simulations trade alike") {
  entt::registry A;
  entt::registry B;
  for (entt::registry* World : {&A, &B}) {
    City(World, kOwner, 1, Rates({{kStone, 100}}), 7);
    City(World, kOwner, 3, Rates({{kStone, 100}}), 50);
    City(World, kOwner + 1, 5, Rates({{kStone, 30}}), 9);
    City(World, kNoOwner, 0, Rates(), 40);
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

TEST_CASE("Starting stock - a market lets go of nothing it keeps back, "
          "however little is wanted, and only what is beyond it") {
  entt::registry Registry;
  const entt::entity Quarry = City(&Registry, kOwner, 0, Rates(), 50);
  Registry.get<CityStockComponent>(Quarry).Reserve = 50;
  WorkBuildings(&Registry);
  CHECK_EQ(StoneIn(Registry, Quarry), 50);

  // 30 beyond it
  Registry.get<CityStockComponent>(Quarry).Stock[kStone] = 80;
  WorkBuildings(&Registry);
  CHECK_EQ(StoneIn(Registry, Quarry), 50);
}

TEST_CASE("Starting stock - a market keeps whichever is more, ten minutes "
          "of what it wants or what it keeps back") {
  // 5 stone a minute wanted keeps 50
  for (const auto [Reserve, Sold] : {std::pair{20, 30}, std::pair{70, 10}}) {
    entt::registry Registry;
    const entt::entity Town =
        City(&Registry, kOwner, 10, Rates({{kStone, 50}}), 80);
    Registry.get<CityStockComponent>(Town).Reserve = Reserve;
    WorkBuildings(&Registry);
    CHECK_EQ(StoneIn(Registry, Town), 80 - Sold);
  }
}

TEST_CASE("Starting stock - each city keeps back only its own stock, "
          "none shared with another") {
  entt::registry Registry;
  const entt::entity Full = City(&Registry, kOwner, 0, Rates(), 100);
  const entt::entity Empty = City(&Registry, kOwner, 0, Rates());
  Registry.get<CityStockComponent>(Full).Reserve = 50;
  Registry.get<CityStockComponent>(Empty).Reserve = 50;
  WorkBuildings(&Registry);
  CHECK_EQ(StoneIn(Registry, Full), 50);
  CHECK_EQ(StoneIn(Registry, Empty), 0);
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
