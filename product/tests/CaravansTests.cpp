// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <entt/entt.hpp>

#include "DetachedRenderQueue.h"
#include "TestGlobe.h"
#include "TestResources.h"
#include "net/CommandCodec.h"
#include "sim/Caravans.h"
#include "sim/CityBuildings.h"
#include "sim/CityComponents.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/EntityBlueprints.h"
#include "sim/Pathfinder.h"
#include "sim/Roads.h"
#include "sim/SimTick.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/TraversalComponents.h"
#include "sim/Treasury.h"
#include "sim/UnitBanners.h"

// caravans: trading buildings' units, buying where a good is cheap and
// selling where it is dear, on round trips from home

namespace {
constexpr auto kPeasants = static_cast<std::size_t>(SocialClass::Peasants);
constexpr int32_t kPlayer = 1;
constexpr int64_t kCoin = kMoneyPerCoin;

std::vector<BiomeType> Land() {
  return {BiomeType::Desert, BiomeType::Forest, BiomeType::Plains,
          BiomeType::Tundra, BiomeType::Ice,    BiomeType::Jungle,
          BiomeType::Swamp,  BiomeType::Steppe, BiomeType::Hills};
}

// a trading post of Levels levels, a worker each, its one caravan carrying 10
// with a purse of 100
BuildingsSpec PostSpec(int32_t Levels = 1) {
  BuildingSpec Post;
  Post.Name = Post.Label = "post";
  Post.Staff[kPeasants] = 1;
  Post.Levels = Levels;
  Post.HasLevels = true;
  Post.PerMinute = Post.Inputs = Post.Upkeep = Rates();
  Post.Caravan = {10, 100, 0.5f, "unit.gltf", Land(), 0.01f, 0.02f};
  Post.Caravan.Fleet = 1;
  BuildingsSpec Spec;
  Spec.Buildings = {Post};
  return Spec;
}

// a market of TestGoods selling stone at Price, holding Stone of it and
// wanting Wanted hundredths of it a minute
CityStockComponent Market(int32_t Price, int32_t Stone, int32_t Wanted) {
  CityStockComponent Stock = StartingStock(TestGoods());
  Stock.Prices[kStone] = Price;
  Stock.Stock[kStone] = Stone;
  Stock.Demand[kStone] = Wanted;
  return Stock;
}

BiomeMask MaskOf(const std::vector<BiomeType>& Biomes) {
  BiomeMask Mask = 0;
  for (const BiomeType Biome : Biomes) Mask |= BiomeBit(Biome);
  return Mask;
}

// two land tiles side by side
std::pair<uint32_t, uint32_t> LandPair(const Globe& G) {
  const auto Land = [&G](uint32_t Tile) {
    const BiomeType Biome = G.GetTile(Tile).GetBiome();
    return Biome != BiomeType::Ocean && Biome != BiomeType::Count;
  };
  for (uint32_t t = 0; t < G.GetTileCount(); ++t) {
    if (G.GetTile(t).GetBiome() != BiomeType::Plains) continue;
    for (uint8_t n = 0; n < G.GetTile(t).GetNeighborCount(); ++n) {
      if (Land(G.GetTile(t).GetNeighbor(n))) {
        return {t, G.GetTile(t).GetNeighbor(n)};
      }
    }
  }
  return {InvalidTileID, InvalidTileID};
}

// the nearest tile a caravan can walk, other than A and B, to either: of
// those beside them, the first, or else the first beside those
uint32_t LandBeside(const Globe& G, uint32_t A, uint32_t B) {
  const std::vector<BiomeType> Walked = Land();
  std::vector<uint32_t> Ring = {A, B};
  for (int Step = 0; Step < 3; ++Step) {
    std::vector<uint32_t> Next;
    for (const uint32_t Tile : Ring) {
      for (uint8_t n = 0; n < G.GetTile(Tile).GetNeighborCount(); ++n) {
        const uint32_t Beside = G.GetTile(Tile).GetNeighbor(n);
        if (Beside == A || Beside == B) continue;
        if (std::find(Walked.begin(), Walked.end(),
                      G.GetTile(Beside).GetBiome()) != Walked.end()) {
          return Beside;
        }
        Next.push_back(Beside);
      }
    }
    Ring = Next;
  }
  return InvalidTileID;
}

// a world of a home city with a trading post selling cheap stone and a
// market of the same player's wanting it, on the test globe
struct TradeWorld {
  const Globe& G = TestGlobe();
  Pathfinder::RegionCache Regions;
  TripLengths Lengths;
  DetachedRenderQueue Render;
  entt::registry Registry;
  entt::entity Home = entt::null;
  entt::entity Away = entt::null;
  uint32_t HomeTile = InvalidTileID;
  uint32_t AwayTile = InvalidTileID;

  explicit TradeWorld(int32_t AwayOwner = kPlayer) {
    std::tie(HomeTile, AwayTile) = LandPair(G);
    REQUIRE_NE(HomeTile, InvalidTileID);
    Home = City(HomeTile, kPlayer, Market(5, 30, 0), PostSpec());
    Away = City(AwayTile, AwayOwner, Market(30, 0, 1000), BuildingsSpec{});
    // the way between them found, as a few ticks would
    const BiomeMask Mask = MaskOf(Land());
    while (!Lengths.Find(G, Mask, AwayTile, HomeTile)) Lengths.Advance(G);
  }

  // a third city of the player's, near the others, its ways to the others
  // found as a few ticks would
  entt::entity AddCity(CityStockComponent Stock) {
    const uint32_t Tile = LandBeside(G, AwayTile, HomeTile);
    REQUIRE_NE(Tile, InvalidTileID);
    const entt::entity Third = City(Tile, kPlayer, std::move(Stock), {});
    const BiomeMask Mask = MaskOf(Land());
    for (const uint32_t From : {HomeTile, AwayTile, Tile}) {
      for (const uint32_t To : {HomeTile, AwayTile, Tile}) {
        while (!Lengths.Find(G, Mask, From, To)) Lengths.Advance(G);
      }
    }
    return Third;
  }

  entt::entity City(uint32_t Tile, int32_t Owner, CityStockComponent Stock,
                    const BuildingsSpec& Spec) {
    const entt::entity Entity = Registry.create();
    Registry.emplace<TransformComponent>(Entity,
                                         G.GetTileSurfacePosition(Tile),
                                         G.GetTileSurfaceNormal(Tile));
    Registry.emplace<OwnershipComponent>(Entity, Owner);
    CityPopulationComponent People;
    People.Heads[kPeasants] = 5;
    People.Wages[kPeasants] = 1;
    Registry.emplace<CityPopulationComponent>(Entity, People);
    Registry.emplace<CityStockComponent>(Entity, std::move(Stock));
    CityBuildingsComponent Buildings = StartingBuildings(Spec, {});
    FillBuildings(&Buildings, People.Heads);
    // as though it had just worked
    Buildings.TicksToWork = 1;
    Registry.emplace<CityBuildingsComponent>(Entity, std::move(Buildings));
    return Entity;
  }

  void Run() {
    RunCaravans(&Registry, &Render.Queue, &G, &Regions, &Lengths);
  }

  CityBuildingsComponent& Buildings() {
    return Registry.get<CityBuildingsComponent>(Home);
  }
  CityStockComponent& Stock(entt::entity City) {
    return Registry.get<CityStockComponent>(City);
  }
  std::vector<entt::entity> Caravans() {
    auto View = Registry.view<CaravanComponent>();
    return {View.begin(), View.end()};
  }
  CaravanComponent& Caravan() {
    return Registry.get<CaravanComponent>(Caravans().at(0));
  }
  bool Heading() {
    return Registry.all_of<PathRequestComponent>(Caravans().at(0));
  }
  // the caravan's way to City walked: it stands there
  void Arrive(entt::entity City) {
    const entt::entity Entity = Caravans().at(0);
    Registry.remove<PathRequestComponent>(Entity);
    Registry.get<TransformComponent>(Entity).Position =
        Registry.get<TransformComponent>(City).Position;
  }
};
}  // namespace

// ------------------------------------------------------------- trading

TEST_CASE("Caravans - the best trade buys what is cheap here and dear "
          "there, as much as it can carry, its purse pays for and the "
          "market can spare") {
  const CityStockComponent From = Market(5, 30, 0);
  const CityStockComponent To = Market(30, 0, 1000);
  Trade Best = BestTrade(From, To, 10, 1000 * kCoin);
  CHECK_EQ(Best.Good, static_cast<int32_t>(kStone));
  CHECK_EQ(Best.Amount, 10);
  // sold at what To's price would be with the load in its stock
  CHECK_EQ(Best.Gain, 10 * (MarketPrice(10, 0, 1000, 10) - 5));
  // a small market pays more for half a load
  Best = BestTrade(From, Market(30, 0, 100), 10, 1000 * kCoin);
  CHECK_EQ(Best.Amount, 5);
  CHECK_EQ(Best.Gain, 5 * (MarketPrice(10, 0, 100, 5) - 5));
  // a purse for 3
  CHECK_EQ(BestTrade(From, To, 10, 15 * kCoin).Amount, 3);
  // a market wanting 2 stone a minute keeps 20 back for itself
  CHECK_EQ(Spare(Market(5, 30, 200), kStone), 10);
  CHECK_EQ(Spare(Market(5, 30, 400), kStone), 0);
  CHECK_EQ(BestTrade(Market(5, 30, 400), To, 10, 1000 * kCoin).Good, kNoGood);
}

TEST_CASE("Caravans - no trade where nothing gains, nor more than the "
          "market there can store, counting what is on its way") {
  const CityStockComponent From = Market(5, 30, 0);
  // dearer here than it would fetch there
  CHECK_EQ(BestTrade(Market(40, 30, 0), Market(30, 0, 100), 10, 1000 * kCoin)
               .Good,
           kNoGood);
  CHECK_EQ(BestTrade(From, From, 10, 1000 * kCoin).Good, kNoGood);
  CityStockComponent To = Market(30, 0, 100);
  To.Storage = 4;
  CHECK_LE(BestTrade(From, To, 10, 1000 * kCoin).Amount, 4);
  To.Inbound[kStone] = 4;
  CHECK_EQ(BestTrade(From, To, 10, 1000 * kCoin).Good, kNoGood);
  // goods on their way count towards its stock, lowering what it pays
  CityStockComponent Coming = Market(30, 0, 100);
  Coming.Inbound[kStone] = 30;
  CHECK_LT(BestTrade(From, Coming, 10, 1000 * kCoin).Gain,
           BestTrade(From, Market(30, 0, 100), 10, 1000 * kCoin).Gain);
  // nothing for an empty purse or no room in the caravan
  CHECK_EQ(BestTrade(From, Market(30, 0, 100), 10, 0).Good, kNoGood);
  CHECK_EQ(BestTrade(From, Market(30, 0, 100), 0, 1000 * kCoin).Good,
           kNoGood);
}

TEST_CASE("Caravans - no cargo of fewer than the caravan's minimum load, "
          "on a trip or on the way back") {
  const CityStockComponent From = Market(5, 30, 0);
  const CityStockComponent Small = Market(30, 0, 100);
  // a half load is the best for a small market, until it is too small
  CHECK_EQ(BestTrade(From, Small, 10, 1000 * kCoin).Amount, 5);
  const Trade Fewest = BestTrade(From, Small, 10, 1000 * kCoin, 6);
  CHECK((Fewest.Good == kNoGood || Fewest.Amount >= 6));
  // none can be a load past what it carries
  CHECK_EQ(BestTrade(From, Small, 10, 1000 * kCoin, 11).Good, kNoGood);
  CHECK_EQ(BestTrade(From, Market(30, 0, 1000), 10, 1000 * kCoin, 10).Amount,
           10);

  BuildingSpec Post = PostSpec().Buildings[0];
  ClassCounts Wages{};
  const CityStockComponent Dear = Market(30, 0, 100);
  const std::vector<TradePartner> Partners = {
      {static_cast<entt::entity>(1), &Dear, 0.1f}};
  CHECK_NE(BestTrip(From, Post, Wages, Partners).Market, entt::null);
  Post.Caravan.MinLoad = 11;
  CHECK_EQ(BestTrip(From, Post, Wages, Partners).Market, entt::null);
}

TEST_CASE("Caravans - a trip takes the ticks there and back at its speed") {
  CHECK_EQ(TripTicks(1.f, 0.5f),
           static_cast<int64_t>(4.f / kSimTickSeconds + 0.5f));
  CHECK_EQ(TripTicks(0.f, 0.5f), 1);
  CHECK_GT(TripTicks(1.f, 0.f), int64_t{1} << 30);
  CHECK_GT(TripTicks(TripLengths::kNoWay, 0.5f), int64_t{1} << 30);
}

TEST_CASE("Caravans - a way's length is found a little at a time, as the "
          "pathfinder walks it, one search serving every way to a city") {
  const Globe& G = TestGlobe();
  const BiomeMask Mask = MaskOf(Land());
  const auto [A, B] = LandPair(G);
  TripLengths Lengths;
  CHECK_EQ(Lengths.Find(G, Mask, A, A), 0.f);
  CHECK_FALSE(Lengths.Find(G, Mask, A, B).has_value());
  CHECK(Lengths.Searching());
  // asked again, still one search
  CHECK_FALSE(Lengths.Find(G, Mask, A, B).has_value());
  Lengths.Advance(G);
  CHECK_FALSE(Lengths.Searching());
  // a step's length times the cost of the tile it enters, or a cheaper way
  // round
  const float Step = (G.GetTileSurfacePosition(B) - G.GetTileSurfacePosition(A))
                         .Length() *
                     BiomeTravelCost(G.GetTile(B).GetBiome());
  REQUIRE(Lengths.Find(G, Mask, A, B).has_value());
  const float Found = *Lengths.Find(G, Mask, A, B);
  CHECK_GT(Found, 0.f);
  CHECK(Found <= doctest::Approx(Step));
  // a mover that can walk none of it has no way
  CHECK_FALSE(Lengths.Find(G, BiomeBit(BiomeType::Ocean), A, B));
  Lengths.Advance(G);
  CHECK_EQ(*Lengths.Find(G, BiomeBit(BiomeType::Ocean), A, B),
           TripLengths::kNoWay);
  // and none of it is kept once cleared
  Lengths.Clear();
  CHECK_FALSE(Lengths.Find(G, Mask, A, B).has_value());
}

TEST_CASE("Caravans - the best trip earns most over its wages, out and "
          "back together, the first on a tie, and none that loses") {
  const BuildingSpec Post = PostSpec().Buildings[0];
  const CityStockComponent Home = Market(5, 30, 0);
  const CityStockComponent Dear = Market(30, 0, 100);
  const CityStockComponent Dearer = Market(40, 0, 200);
  ClassCounts Wages{};
  Wages[kPeasants] = 1;
  const auto Make = [](int i) { return static_cast<entt::entity>(i); };
  const float Near = 0.1f;
  Trip Best = BestTrip(Home, Post, Wages,
                       {{Make(1), &Dear, Near}, {Make(2), &Dearer, Near}});
  CHECK_EQ(Best.Market, Make(2));
  CHECK_EQ(Best.Out.Good, static_cast<int32_t>(kStone));
  CHECK_EQ(Best.Ticks, TripTicks(Near, 0.5f));
  // further, it takes longer and earns less for its wages
  CHECK_LT(BestTrip(Home, Post, Wages, {{Make(1), &Dear, 10.f}}).Earns,
           BestTrip(Home, Post, Wages, {{Make(1), &Dear, Near}}).Earns);
  CHECK_EQ(BestTrip(Home, Post, Wages,
                    {{Make(1), &Dear, 10.f}, {Make(2), &Dear, Near}})
               .Market,
           Make(2));
  CHECK_EQ(Best.Earns, Best.Gross - Best.Ticks);
  CHECK_EQ(BestTrip(Home, Post, Wages,
                    {{Make(1), &Dear, Near}, {Make(2), &Dear, Near}})
               .Market,
           Make(1));
  // the way back pays too: a cheap good there, dear at home
  CityStockComponent Back = Market(30, 0, 100);
  Back.Prices[kWood] = 2;
  Back.Stock[kWood] = 30;
  CHECK_EQ(BestTrip(Home, Post, Wages, {{Make(1), &Back, Near}})
               .Gross,
           (BestTrade(Home, Back, 10, 100 * kCoin).Gain +
            BestTrade(Back, Home, 10, 100 * kCoin).Gain) *
               kCoin);
  // wages that eat the gain, a partner too far, or none
  Wages[kPeasants] = 100000000;
  CHECK_EQ(BestTrip(Home, Post, Wages, {{Make(1), &Dear, Near}}).Market,
           entt::null);
  CHECK_EQ(BestTrip(Home, Post, ClassCounts{}, {}).Market, entt::null);
}

TEST_CASE("Caravans - a discounted trip, as a village's with its parent, "
          "eats and costs its wages less, so earns more") {
  BuildingSpec Post = PostSpec().Buildings[0];
  Post.Caravan.Food = Rates({{kMeat, 100}});
  const CityStockComponent Home = Market(5, 30, 0);
  const CityStockComponent Dear = Market(30, 0, 100);
  ClassCounts Wages{};
  Wages[kPeasants] = 1;
  const entt::entity There = static_cast<entt::entity>(1);
  const Trip Full = BestTrip(Home, Post, Wages, {{There, &Dear, 1.f}});
  const Trip Half = BestTrip(Home, Post, Wages, {{There, &Dear, 1.f, 50}});
  REQUIRE_GT(Full.Food, 0);
  CHECK_EQ(Half.Food, Full.Food / 2);
  CHECK_EQ(Half.Earns, Half.Gross - Half.Ticks / 2);
  CHECK_GT(Half.Earns, Full.Earns);
  // all of it off, and nothing past the whole
  CHECK_EQ(BestTrip(Home, Post, Wages, {{There, &Dear, 1.f, 100}}).Food, 0);
  CHECK_EQ(BestTrip(Home, Post, Wages, {{There, &Dear, 1.f, 250}}).Food, 0);
  CHECK_EQ(BestTrip(Home, Post, Wages, {{There, &Dear, 1.f, -50}}).Food,
           Full.Food);
}

TEST_CASE("Caravans - a caravan eats as it walks, bought at its market's "
          "prices, and nothing without food or a way to walk") {
  CaravanSpec Spec;
  Spec.Food = Rates({{kMeat, 200}, {kStone, 50}});
  const CityStockComponent Here = Market(8, 0, 0);
  const int64_t PerLength = (2 * 15 + 50 * 8 / 100) * kCoin;
  CHECK_EQ(FoodCost(Here, Spec, 1.f), PerLength);
  CHECK_EQ(FoodCost(Here, Spec, 0.5f), PerLength / 2);
  CHECK_EQ(FoodCost(Here, Spec, 0.f), 0);
  CHECK_EQ(FoodCost(Here, Spec, TripLengths::kNoWay), 0);
  CHECK_EQ(FoodCost(Here, CaravanSpec{}, 5.f), 0);
  // a list of food longer than the market's goods is cut short
  Spec.Food.resize(100, 100);
  CHECK_EQ(FoodCost(Here, Spec, 1.f), PerLength);
}

TEST_CASE("Caravans - a trip's food comes off what it earns, so a near trade "
          "of a small gain can beat a far one of a larger") {
  BuildingSpec Post = PostSpec().Buildings[0];
  const CityStockComponent Home = Market(5, 30, 0);
  const CityStockComponent Near = Market(30, 0, 100);
  const CityStockComponent Far = Market(40, 0, 200);
  const ClassCounts Wages{};
  const auto Make = [](int i) { return static_cast<entt::entity>(i); };
  const std::vector<TradePartner> Partners = {{Make(1), &Far, 1.f},
                                              {Make(2), &Near, 0.1f}};
  // fed on nothing, the dearer market wins
  const Trip Fed = BestTrip(Home, Post, Wages, Partners);
  REQUIRE_EQ(Fed.Market, Make(1));
  CHECK_EQ(Fed.Food, 0);
  // eating a meat for each unit walked, the trip costs what it eats
  Post.Caravan.Food = Rates({{kMeat, 100}});
  const Trip Eating = BestTrip(Home, Post, Wages, {{Make(1), &Far, 1.f}});
  CHECK_EQ(Eating.Food, FoodCost(Home, Post.Caravan, 2.f));
  CHECK_GT(Eating.Food, 0);
  CHECK_EQ(Fed.Gross - Eating.Gross, Eating.Food);
  CHECK_EQ(Eating.Earns, Eating.Gross);
  // and the far market no longer pays more than the near
  Post.Caravan.Food = Rates({{kMeat, 250}});
  const Trip Chosen = BestTrip(Home, Post, Wages, Partners);
  CHECK_EQ(Chosen.Market, Make(2));
  CHECK_EQ(Chosen.Food, FoodCost(Home, Post.Caravan, 0.2f));
  // food it can't pay for out of its purse is a trip not made
  Post.Caravan.Food = Rates({{kMeat, 100000}});
  CHECK_EQ(BestTrip(Home, Post, Wages, Partners).Market, entt::null);
}

TEST_CASE("Caravans - a hop goes to the market that gains most over going "
          "straight home, less the food and wages of the longer way") {
  BuildingSpec Post = PostSpec().Buildings[0];
  CityStockComponent Here = Market(30, 0, 0);
  Here.Prices[kWood] = 2;
  Here.Stock[kWood] = 30;
  const CityStockComponent Home = Market(5, 30, 0);
  CityStockComponent Wants = Market(30, 0, 0);
  Wants.Demand[kWood] = 1000;
  const CityStockComponent Glut = Market(30, 0, 0);
  const auto Make = [](int i) { return static_cast<entt::entity>(i); };
  const ClassCounts Wages{};
  const std::vector<HopPartner> Partners = {
      {Make(1), &Glut, 0.1f, 0.2f}, {Make(2), &Wants, 0.1f, 0.2f}};
  const int64_t Purse = 100 * kCoin;

  const Hop Best = BestHop(Here, Home, Post, Wages, Purse, 0.2f, Partners);
  CHECK_EQ(Best.City, Make(2));
  CHECK_EQ(Best.Out.Good, static_cast<int32_t>(kWood));
  CHECK_GT(Best.Extra, 0);
  CHECK_EQ(Best.Food, 0);
  // what the way home would have gained is not counted twice
  CHECK_EQ(Best.Extra,
           (Best.Out.Gain - BestTrade(Here, Home, 10, Purse).Gain) * kCoin);
  // the first on a tie
  CHECK_EQ(BestHop(Here, Home, Post, Wages, Purse, 0.2f,
                   {{Make(5), &Wants, 0.1f, 0.2f},
                    {Make(6), &Wants, 0.1f, 0.2f}})
               .City,
           Make(5));
  // a longer way eats and is paid for
  Post.Caravan.Food = Rates({{kMeat, 100}});
  const Hop Far = BestHop(Here, Home, Post, Wages, Purse, 0.2f,
                          {{Make(2), &Wants, 1.f, 1.f}});
  CHECK_EQ(Far.Food, FoodCost(Home, Post.Caravan, 1.f + 1.f - 0.2f));
  CHECK_GT(Far.Food, 0);
  CHECK_LT(Far.Extra, Best.Extra);
  ClassCounts Paid{};
  Paid[kPeasants] = 100000000;
  CHECK_EQ(BestHop(Here, Home, Post, Paid, Purse, 0.2f, Partners).City,
           entt::null);
  // none where nothing gains, nothing to go on to, or no stock known
  CHECK_EQ(BestHop(Here, Home, Post, Wages, Purse, 0.2f,
                   {{Make(1), &Glut, 0.1f, 0.2f}})
               .City,
           entt::null);
  CHECK_EQ(BestHop(Here, Home, Post, Wages, Purse, 0.2f, {}).City,
           entt::null);
  CHECK_EQ(BestHop(Here, Home, Post, Wages, Purse, 0.2f,
                   {{Make(1), nullptr, 0.1f, 0.2f}})
               .City,
           entt::null);
  CHECK_EQ(BestHop(Here, Home, Post, Wages, 0, 0.2f, Partners).City,
           entt::null);
}

// ------------------------------------------------------------ the trip

TEST_CASE("Caravans - a staffed trading post gains a caravan, its owners "
          "paying its purse, which buys at home and sets out for the "
          "market it sells best at") {
  TradeWorld World;
  World.Run();
  REQUIRE_EQ(World.Caravans().size(), 1u);
  CHECK_EQ(World.Buildings().Caravans[0], 1);
  CHECK_EQ(World.Buildings().Traded[0], -100 * kCoin);
  CHECK_GT(World.Buildings().TradeWorth[0], 0);
  const CaravanComponent& Caravan = World.Caravan();
  CHECK_EQ(Caravan.Home, World.Home);
  CHECK_EQ(Caravan.Leg, CaravanLeg::Out);
  CHECK_EQ(Caravan.Market, World.Away);
  CHECK_EQ(Caravan.Good, static_cast<int32_t>(kStone));
  CHECK_EQ(Caravan.Cargo, 10);
  CHECK_EQ(Caravan.Purse, 50 * kCoin);
  CHECK_EQ(World.Stock(World.Home).Stock[kStone], 20);
  CHECK_EQ(World.Stock(World.Away).Inbound[kStone], 10);
  CHECK(World.Heading());
  CHECK_EQ(World.Registry.get<OwnershipComponent>(World.Caravans()[0]).PlayerID,
           kPlayer);
  // under way, nothing more happens
  World.Run();
  CHECK_EQ(World.Caravans().size(), 1u);
  CHECK_EQ(World.Caravan().Cargo, 10);
}

TEST_CASE("Caravans - none sets out for a market whose way isn't found yet, "
          "and the way is asked for") {
  TradeWorld World;
  World.Lengths.Clear();
  World.Run();
  REQUIRE_EQ(World.Caravans().size(), 1u);
  CHECK_EQ(World.Caravan().Leg, CaravanLeg::Home);
  CHECK_EQ(World.Buildings().TradeWorth[0], 0);
  CHECK(World.Lengths.Searching());
  // the next tick finds it, and the caravan sets out
  World.Run();
  CHECK_EQ(World.Caravan().Leg, CaravanLeg::Out);
  CHECK_GT(World.Buildings().TradeWorth[0], 0);
}

TEST_CASE("Caravans - one sells its cargo where it arrives, comes home and "
          "pays its owners what its purse gained") {
  TradeWorld World;
  World.Run();
  World.Arrive(World.Away);
  World.Run();
  CHECK_EQ(World.Stock(World.Away).Stock[kStone], 10);
  CHECK_EQ(World.Stock(World.Away).Inbound[kStone], 0);
  CHECK_EQ(World.Caravan().Leg, CaravanLeg::Back);
  CHECK_EQ(World.Caravan().Cargo, 0);
  CHECK_EQ(World.Caravan().Purse, (50 + 10 * 30) * kCoin);
  CHECK(World.Heading());

  World.Arrive(World.Home);
  World.Buildings().Traded[0] = 0;
  World.Buildings().TicksToWork = 2;
  World.Run();
  CHECK_EQ(World.Caravan().Leg, CaravanLeg::Home);
  CHECK_EQ(World.Caravan().Purse, 100 * kCoin);
  CHECK_EQ(World.Buildings().Traded[0], 250 * kCoin);
  // and waits for its city's turn to set out again
  CHECK_FALSE(World.Heading());
}

// a world whose caravan, at Away with stone sold, may go on to a third
// city that pays dear for the wood Away sells cheap
struct HopWorld : TradeWorld {
  entt::entity Third = entt::null;
  explicit HopWorld(int32_t Stops) {
    Buildings().Buildings[0].Caravan.Stops = Stops;
    CityStockComponent& Cheap = Stock(Away);
    Cheap.Prices[kWood] = 2;
    Cheap.Stock[kWood] = 30;
    CityStockComponent Wants = Market(30, 0, 0);
    Wants.Demand[kWood] = 1000;
    Third = AddCity(std::move(Wants));
  }
};

TEST_CASE("Caravans - one may go on to another market that pays more than "
          "home, trading in each, and come home from the last") {
  HopWorld World(2);
  World.Run();
  REQUIRE_EQ(World.Caravan().Leg, CaravanLeg::Out);
  REQUIRE_EQ(World.Caravan().Market, World.Away);
  CHECK_EQ(World.Caravan().Source, World.Home);
  World.Arrive(World.Away);
  World.Run();
  // it sold its stone and bought wood for the third city, not for home
  CHECK_EQ(World.Caravan().Leg, CaravanLeg::Out);
  CHECK_EQ(World.Caravan().Market, World.Third);
  CHECK_EQ(World.Caravan().Source, World.Away);
  CHECK_EQ(World.Caravan().Stops, 1);
  CHECK_EQ(World.Caravan().Good, static_cast<int32_t>(kWood));
  CHECK_EQ(World.Caravan().Cargo, 10);
  CHECK_EQ(World.Stock(World.Away).Stock[kStone], 10);
  CHECK_EQ(World.Stock(World.Away).Inbound[kStone], 0);
  CHECK_EQ(World.Stock(World.Third).Inbound[kWood], 10);
  CHECK_EQ(World.Stock(World.Home).Inbound[kWood], 0);
  CHECK_EQ(Outgoing(World.Registry, World.Away)[kWood], 10);
  CHECK(World.Heading());

  // it has had its markets, so it sells there and heads home
  World.Arrive(World.Third);
  World.Run();
  CHECK_EQ(World.Stock(World.Third).Stock[kWood], 10);
  CHECK_EQ(World.Stock(World.Third).Inbound[kWood], 0);
  CHECK_EQ(World.Caravan().Leg, CaravanLeg::Back);
  CHECK_EQ(World.Caravan().Stops, 2);
  CHECK_EQ(World.Caravan().Cargo, 0);
  CHECK_GT(World.Caravan().Purse, 100 * kCoin);
  World.Arrive(World.Home);
  World.Buildings().TicksToWork = 2;
  World.Run();
  CHECK_EQ(World.Caravan().Leg, CaravanLeg::Home);
  CHECK_EQ(World.Caravan().Stops, 0);
  CHECK_EQ(World.Caravan().Source, entt::null);
  CHECK_EQ(World.Caravan().Purse, 100 * kCoin);
  CHECK_GT(World.Buildings().Traded[0], 0);
}

TEST_CASE("Caravans - one goes straight home if its building allows one "
          "market, or the hop costs more than it gains") {
  HopWorld Single(1);
  Single.Run();
  Single.Arrive(Single.Away);
  Single.Run();
  CHECK_EQ(Single.Caravan().Leg, CaravanLeg::Back);
  CHECK_EQ(Single.Caravan().Market, Single.Away);
  CHECK_EQ(Single.Caravan().Source, Single.Away);
  CHECK_EQ(Single.Stock(Single.Third).Inbound[kWood], 0);

  // eating more than the longer way pays for
  HopWorld Hungry(2);
  Hungry.Run();
  Hungry.Buildings().Buildings[0].Caravan.Food = Rates({{kMeat, 10000000}});
  Hungry.Arrive(Hungry.Away);
  Hungry.Run();
  CHECK_EQ(Hungry.Caravan().Leg, CaravanLeg::Back);
  CHECK_EQ(Hungry.Caravan().Market, Hungry.Away);
  CHECK_EQ(Hungry.Stock(Hungry.Third).Inbound[kWood], 0);
}

TEST_CASE("Caravans - one brings a cargo home from where it sold, and "
          "home's market counts it coming") {
  TradeWorld World;
  CityStockComponent& Away = World.Stock(World.Away);
  Away.Prices[kWood] = 2;
  Away.Stock[kWood] = 30;
  World.Stock(World.Home).Demand[kWood] = 1000;
  World.Run();
  World.Arrive(World.Away);
  World.Run();
  CHECK_EQ(World.Caravan().Good, static_cast<int32_t>(kWood));
  CHECK_EQ(World.Caravan().Cargo, 10);
  CHECK_EQ(World.Stock(World.Away).Stock[kWood], 20);
  CHECK_EQ(World.Stock(World.Home).Inbound[kWood], 10);
  World.Arrive(World.Home);
  World.Run();
  CHECK_EQ(World.Stock(World.Home).Stock[kWood], 10);
  CHECK_EQ(World.Stock(World.Home).Inbound[kWood], 0);
  CHECK_EQ(World.Caravan().Cargo, 0);
}

TEST_CASE("Caravans - a caravan more than its staffed levels pays its purse "
          "back and goes, once home") {
  TradeWorld World;
  // nothing there wants stone
  World.Stock(World.Away).Demand[kStone] = 0;
  World.Run();
  REQUIRE_EQ(World.Caravan().Leg, CaravanLeg::Home);
  World.Buildings().Levels[0] = 0;
  World.Run();
  CHECK(World.Caravans().empty());
  CHECK_EQ(World.Buildings().Caravans[0], 0);
  CHECK_EQ(World.Buildings().Traded[0], 0);
}

TEST_CASE("Caravans - one made surplus by a post's staffing ebbing waits at "
          "home, not paying back, until the post is shut") {
  TradeWorld World;
  World.Stock(World.Away).Demand[kStone] = 0;
  World.Run();
  REQUIRE_EQ(World.Caravan().Leg, CaravanLeg::Home);
  const entt::entity Waiting = World.Caravans()[0];
  // staffed levels fall short of the caravans, but the post still hires
  World.Buildings().Staffing.assign(World.Buildings().Levels.size(), 25);
  World.Buildings().Staffed[0] = ClassCounts{};
  for (int i = 0; i < 3; ++i) World.Run();
  REQUIRE_EQ(World.Caravans().size(), 1u);
  CHECK_EQ(World.Caravans()[0], Waiting);
  CHECK_EQ(World.Buildings().Caravans[0], 1);
  // shut, it pays its purse back
  World.Buildings().Staffing[0] = 0;
  World.Run();
  CHECK(World.Caravans().empty());
  CHECK_EQ(World.Buildings().Caravans[0], 0);
}

TEST_CASE("Caravans - one whose way is blocked or whose market is gone "
          "heads home; one that can't get home, or whose home is gone, is "
          "lost") {
  TradeWorld World;
  World.Run();
  // its search failed: it stands at home, its way to market unfound
  World.Registry.remove<PathRequestComponent>(World.Caravans()[0]);
  World.Run();
  CHECK_EQ(World.Caravan().Leg, CaravanLeg::Back);
  CHECK_EQ(World.Caravan().Cargo, 10);
  CHECK_EQ(World.Stock(World.Away).Inbound[kStone], 0);
  CHECK_EQ(World.Stock(World.Home).Inbound[kStone], 10);
  // home already, it is back: its cargo back in the stock
  World.Run();
  CHECK_EQ(World.Caravan().Leg, CaravanLeg::Home);
  CHECK_EQ(World.Stock(World.Home).Stock[kStone], 30);

  // out again, and its market gone
  World.Buildings().TicksToWork = 1;
  World.Run();
  REQUIRE_EQ(World.Caravan().Leg, CaravanLeg::Out);
  World.Arrive(World.Home);
  World.Registry.destroy(World.Away);
  World.Run();
  CHECK_EQ(World.Caravan().Leg, CaravanLeg::Back);

  // stuck away from home on its way back
  World.Registry.get<TransformComponent>(World.Caravans()[0]).Position =
      -World.Registry.get<TransformComponent>(World.Home).Position;
  World.Run();
  CHECK(World.Caravans().empty());
  CHECK_EQ(World.Buildings().Caravans[0], 0);

  TradeWorld Orphans;
  Orphans.Run();
  REQUIRE_EQ(Orphans.Caravans().size(), 1u);
  Orphans.Registry.destroy(Orphans.Home);
  Orphans.Run();
  CHECK(Orphans.Caravans().empty());
  CHECK_EQ(Orphans.Stock(Orphans.Away).Inbound[kStone], 0);
}

TEST_CASE("Caravans - none trade with another player's markets, and nothing "
          "happens without a globe") {
  TradeWorld World(kPlayer + 1);
  World.Run();
  REQUIRE_EQ(World.Caravans().size(), 1u);
  CHECK_EQ(World.Caravan().Leg, CaravanLeg::Home);
  CHECK_EQ(World.Buildings().TradeWorth[0], 0);

  TradeWorld Bare;
  RunCaravans(&Bare.Registry, &Bare.Render.Queue, nullptr, &Bare.Regions,
              &Bare.Lengths);
  CHECK(Bare.Caravans().empty());
}

TEST_CASE("Caravans - a trading post's purses and takings reach its owners "
          "on its city's turn, and it pays while its trips do") {
  TradeWorld World;
  const int64_t Before = MoneyOf(World.Registry, kPlayer);
  World.Run();
  WorkBuildings(&World.Registry);
  // the purse is taken in, and charged to them a minute's share a turn
  CHECK_EQ(World.Buildings().Traded[0], 0);
  CHECK_LT(World.Buildings().Stream[0], 0);
  CHECK_GE(MoneyOf(World.Registry, kPlayer), Before - 100);
  CHECK_LE(World.Buildings().Stream[0] / kCoin, 0);
  CHECK_FALSE(World.Buildings().Buildings[0].IsService());
  RankBuildings(&World.Buildings(), World.Stock(World.Home).Prices);
  const int64_t Worth = World.Buildings().TradeWorth[0];
  CHECK_EQ(World.Buildings().Worth[0], Worth);
  // its one worker's wage against what the trip is worth
  ClassCounts Wages{};
  Wages[kPeasants] = static_cast<int32_t>(Worth);
  CHECK(Pays(World.Buildings(), 0, Wages));
  Wages[kPeasants] += 1;
  CHECK_FALSE(Pays(World.Buildings(), 0, Wages));
}

TEST_CASE("Caravans - two simulations trade alike, and the state hash sees "
          "caravans") {
  TradeWorld A;
  TradeWorld B;
  const uint64_t Before = HashSimulation(A.Registry);
  for (int i = 0; i < 3; ++i) {
    A.Run();
    B.Run();
  }
  CHECK_EQ(HashSimulation(A.Registry), HashSimulation(B.Registry));
  CHECK_NE(HashSimulation(A.Registry), Before);
  A.Caravan().Purse += 1;
  CHECK_NE(HashSimulation(A.Registry), HashSimulation(B.Registry));
}

// ----------------------------------------------------------- blueprints

TEST_CASE("Caravans - a building's caravan is read, refused if it carries "
          "nothing, has no purse or mesh, and goes over the wire") {
  const auto With = [](const std::string& Caravan, std::string* Why) {
    return EntityCatalogue::Parse(
        R"({ "destroy_label": "DES", )" + TestGoodsJson() + R"(
      "found_without_selection": [ "town" ],
      "blueprints": [ { "name": "town", "label": "TOWN", "archetype": "city",
        "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
        "units_per_minute": 0, "buildings": { "rings": 0, "list": [
          { "name": "post", "label": "Post", "staff": { "peasants": 1 },
            "levels": 1, "caravan": )" + Caravan + " } ] } } ] }",
        Why);
  };
  std::string Why;
  const std::optional<EntityCatalogue> Read =
      With(R"({ "capacity": 10, "purse": 100, "speed": 0.5,
        "mesh": "unit.gltf", "pick_radius": 0.01, "pick_height": 0.02,
        "biomes": [ "Plains" ] })",
           &Why);
  REQUIRE_MESSAGE(Read.has_value(), Why);
  const BuildingSpec& Post = Read->Find("town")->Buildings.Buildings[0];
  CHECK(Post.Trades());
  CHECK_EQ(Post.Caravan.Capacity, 10);
  CHECK_EQ(Post.Caravan.Purse, 100);
  CHECK_EQ(Post.Caravan.Speed, 0.5f);
  CHECK_EQ(Post.Caravan.Mesh, "unit.gltf");
  CHECK_EQ(Post.Caravan.Biomes, std::vector<BiomeType>{BiomeType::Plains});
  CHECK_EQ(Post.Caravan.PickRadius, 0.01f);
  CHECK_EQ(Post.Caravan.PickHeight, 0.02f);
  for (const char* Bad :
       {R"({ "capacity": 0, "purse": 100, "speed": 0.5, "mesh": "m",
             "pick_radius": 0.01, "pick_height": 0.02,
             "biomes": [ "Plains" ] })",
        R"({ "capacity": 10, "purse": 0, "speed": 0.5, "mesh": "m",
             "pick_radius": 0.01, "pick_height": 0.02,
             "biomes": [ "Plains" ] })",
        R"({ "capacity": 10, "purse": 100, "speed": 0.5, "mesh": "",
             "pick_radius": 0.01, "pick_height": 0.02,
             "biomes": [ "Plains" ] })",
        R"({ "capacity": 10, "purse": 100, "speed": 0, "mesh": "m",
             "pick_radius": 0.01, "pick_height": 0.02,
             "biomes": [ "Plains" ] })",
        R"({ "capacity": 10, "purse": 100, "speed": 0.5, "mesh": "m",
             "pick_height": 0.02, "biomes": [ "Plains" ] })",
        R"({ "capacity": 10, "purse": 100, "speed": 0.5, "mesh": "m",
             "pick_radius": 0.01, "pick_height": 0, "biomes": [ "Plains" ] })",
        R"(5)"}) {
    CHECK_FALSE(With(Bad, &Why).has_value());
    CHECK_NE(Why.find("caravan"), std::string::npos);
  }

  SpawnCityCommand Town("n", "", "e", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
                        {BiomeType::Plains}, 30, 2);
  Town.Buildings.Buildings = {Post};
  std::vector<uint8_t> Wire;
  CommandCodec::Encode(QueuedCommand{1, 2, 0, Town}, &Wire);
  size_t Offset = 0;
  const std::optional<QueuedCommand> Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  CHECK_EQ(std::get<SpawnCityCommand>(Got->Command).Buildings.Buildings[0],
           Post);
}

TEST_CASE("Caravans - the game's cities can build a trading post, whose "
          "caravans walk the land") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const BuildingsSpec& Buildings = Game->Find("city")->Buildings;
  const auto Post = std::find_if(
      Buildings.Buildings.begin(), Buildings.Buildings.end(),
      [](const BuildingSpec& Each) { return Each.Name == "trading_post"; });
  REQUIRE(Post != Buildings.Buildings.end());
  CHECK(Post->Trades());
  CHECK_GT(Post->Cost, 0);
  CHECK_EQ(Post->Caravan.Biomes, Land());
}

// ------------------------------------------------------- seeing trade

TEST_CASE("Caravans - a caravan reports its home, building, market, cargo, "
          "purse and expected profit, and nothing past what it can find") {
  TradeWorld World;
  World.Registry.emplace<CityNameComponent>(World.Home, "Ashford");
  World.Registry.emplace<CityNameComponent>(World.Away, "Brindle");
  World.Run();
  const entt::entity Caravan = World.Caravans().at(0);
  const CaravanReport Report = ReportCaravan(World.Registry, Caravan);
  CHECK_EQ(Report.Home, "Ashford");
  CHECK_EQ(Report.Building, "post");
  CHECK_EQ(Report.Leg, CaravanLeg::Out);
  CHECK_EQ(Report.Market, "Brindle");
  CHECK_EQ(Report.Good, TestGoods()[kStone].Label);
  CHECK_EQ(Report.Cargo, 10);
  CHECK_EQ(Report.Purse, 50);
  CHECK_GT(Report.Expected, 0);
  CHECK_EQ(Report.Expected, World.Caravan().Expected);

  // a city that is no caravan has no report, and one whose home and market
  // are gone names neither
  CHECK_EQ(ReportCaravan(World.Registry, World.Home), CaravanReport{});
  World.Registry.destroy(World.Away);
  World.Registry.destroy(World.Home);
  const CaravanReport Lost = ReportCaravan(World.Registry, Caravan);
  CHECK(Lost.Home.empty());
  CHECK(Lost.Market.empty());
  CHECK(Lost.Building.empty());
  CHECK(Lost.Good.empty());
  CHECK_EQ(Lost.Cargo, 10);
}

TEST_CASE("Caravans - what caravans carry out of a city is counted for its "
          "market, and what they bring home for the city they bought it") {
  TradeWorld World;
  CHECK_EQ(Outgoing(World.Registry, World.Home)[kStone], 0);
  World.Run();
  // bought at home, on the way out
  CHECK_EQ(Outgoing(World.Registry, World.Home)[kStone], 10);
  CHECK_EQ(Outgoing(World.Registry, World.Away)[kStone], 0);
  // on the way back, carrying what it bought at its market
  World.Caravan().Leg = CaravanLeg::Back;
  World.Caravan().Source = World.Away;
  World.Caravan().Good = kWood;
  World.Caravan().Cargo = 4;
  CHECK_EQ(Outgoing(World.Registry, World.Home)[kStone], 0);
  CHECK_EQ(Outgoing(World.Registry, World.Away)[kWood], 4);
  // nothing for a caravan waiting at home, or a city with no market
  World.Caravan().Leg = CaravanLeg::Home;
  CHECK_EQ(Outgoing(World.Registry, World.Away)[kWood], 0);
  CHECK(Outgoing(World.Registry, World.Registry.create()).empty());
}

TEST_CASE("Caravans - a caravan is named for its home city, on its banner, "
          "and follows the city's name") {
  CHECK_EQ(CaravanTitle("Sargot"), "Sargot city caravan");
  CHECK_EQ(CaravanTitle(""), "City caravan");

  TradeWorld World;
  World.Run();
  const entt::entity Caravan = World.Caravans().at(0);
  const auto* Banner = World.Registry.try_get<BannerComponent>(Caravan);
  REQUIRE(Banner != nullptr);
  CHECK_EQ(Banner->Spec.Caption, "City caravan");
  CHECK_EQ(Banner->Spec.Tier, BuildingSpec{}.Caravan.Banner);
  CHECK_EQ(Banner->Lift, 0.02f);

  World.Registry.emplace<CityNameComponent>(World.Home, "Sargot");
  World.Run();
  CHECK_EQ(World.Registry.get<BannerComponent>(Caravan).Spec.Caption,
           "Sargot city caravan");
  // its banner is laid out as any unit's, and says nothing of its cargo
  const std::vector<UnitBanner> Banners = BannersIn(World.Registry);
  const auto Found = std::find_if(
      Banners.begin(), Banners.end(),
      [Caravan](const UnitBanner& Each) { return Each.Entity == Caravan; });
  REQUIRE(Found != Banners.end());
  CHECK_EQ(Found->Caption, "Sargot city caravan");
  CHECK_EQ(Found->Owner, kPlayer);
}

TEST_CASE("Caravans - a caravan's minimum load and banner tier are read, "
          "and refused if out of range or naming no tier") {
  const auto With = [](const std::string& Extra, std::string* Why) {
    return EntityCatalogue::Parse(
        R"({ "destroy_label": "DES", )" + TestGoodsJson() + R"(
      "banner_tiers": { "minor": { "shrink_from": 1.6, "hide_from": 2.6 } },
      "found_without_selection": [ "town" ],
      "blueprints": [ { "name": "town", "label": "TOWN", "archetype": "city",
        "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
        "units_per_minute": 0, "buildings": { "rings": 0, "list": [
          { "name": "post", "label": "Post", "staff": { "peasants": 1 },
            "levels": 1, "caravan": { "capacity": 10, "purse": 100,
              "speed": 0.5, "mesh": "unit.gltf", "pick_radius": 0.01,
              "pick_height": 0.02, "biomes": [ "Plains" ])" + Extra +
            " } } ] } } ] }",
        Why);
  };
  std::string Why;
  const std::optional<EntityCatalogue> Plain = With("", &Why);
  REQUIRE_MESSAGE(Plain.has_value(), Why);
  const CaravanSpec& Default =
      Plain->Find("town")->Buildings.Buildings[0].Caravan;
  CHECK_EQ(Default.MinLoad, 1);
  CHECK_EQ(Default.Banner, BannerTier{});

  CHECK_EQ(Default.Food, Rates());

  const std::optional<EntityCatalogue> Set = With(
      R"(, "min_load": 3, "banner": "minor", "food": { "meat": 0.5 })", &Why);
  REQUIRE_MESSAGE(Set.has_value(), Why);
  const CaravanSpec& Read = Set->Find("town")->Buildings.Buildings[0].Caravan;
  CHECK_EQ(Read.MinLoad, 3);
  CHECK_EQ(Read.Banner, BannerTier{1.6f, 2.6f});
  CHECK_EQ(Read.Food, Rates({{kMeat, 50}}));
  CHECK_EQ(Default.Stops, 1);
  const std::optional<EntityCatalogue> Hopping =
      With(R"(, "stops": 3)", &Why);
  REQUIRE_MESSAGE(Hopping.has_value(), Why);
  CHECK_EQ(Hopping->Find("town")->Buildings.Buildings[0].Caravan.Stops, 3);
  CHECK_EQ(Default.Fleet, 3);
  CHECK_EQ(Default.Growth, 0);
  CHECK_EQ(Default.Saving, 0);
  CHECK_EQ(Default.Running, 100);
  const std::optional<EntityCatalogue> Levelled = With(
      R"(, "fleet": 2, "growth": 60, "saving": 4, "running": 50)", &Why);
  REQUIRE_MESSAGE(Levelled.has_value(), Why);
  const CaravanSpec& Scaled =
      Levelled->Find("town")->Buildings.Buildings[0].Caravan;
  CHECK_EQ(Scaled.Fleet, 2);
  CHECK_EQ(Scaled.Growth, 60);
  CHECK_EQ(Scaled.Saving, 4);
  CHECK_EQ(Scaled.Running, 50);

  for (const char* Bad :
       {R"(, "min_load": 0)", R"(, "min_load": 11)", R"(, "min_load": "3")",
        R"(, "banner": "huge")", R"(, "banner": 4)",
        R"(, "stops": 0)", R"(, "stops": 17)", R"(, "stops": "2")",
        R"(, "fleet": 0)", R"(, "fleet": 17)", R"(, "fleet": "3")",
        R"(, "growth": -1)", R"(, "saving": -1)", R"(, "saving": 101)",
        R"(, "running": -1)", R"(, "running": "50")",
        R"(, "food": { "gold": 1 })", R"(, "food": { "meat": -1 })",
        R"(, "food": { "meat": "a lot" })", R"(, "food": 3)"}) {
    CHECK_FALSE(With(Bad, &Why).has_value());
    CHECK_NE(Why.find("caravan"), std::string::npos);
  }
}

TEST_CASE("Caravans - the game's trading post's caravans have a banner "
          "and a minimum load") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const BuildingsSpec& Buildings = Game->Find("city")->Buildings;
  const auto Post = std::find_if(
      Buildings.Buildings.begin(), Buildings.Buildings.end(),
      [](const BuildingSpec& Each) { return Each.Name == "trading_post"; });
  REQUIRE(Post != Buildings.Buildings.end());
  CHECK_GT(Post->Caravan.MinLoad, 1);
  CHECK_LE(Post->Caravan.MinLoad, Post->Caravan.Capacity);
  CHECK_NE(Post->Caravan.Banner, BannerTier{});
}

TEST_CASE("Caravans - the game's trading post's caravans may trade in more "
          "than one market") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const BuildingsSpec& Buildings = Game->Find("city")->Buildings;
  const auto Post = std::find_if(
      Buildings.Buildings.begin(), Buildings.Buildings.end(),
      [](const BuildingSpec& Each) { return Each.Name == "trading_post"; });
  REQUIRE(Post != Buildings.Buildings.end());
  CHECK_GT(Post->Caravan.Stops, 1);
}

TEST_CASE("Caravans - the game's trading post's caravans eat") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const BuildingsSpec& Buildings = Game->Find("city")->Buildings;
  const auto Post = std::find_if(
      Buildings.Buildings.begin(), Buildings.Buildings.end(),
      [](const BuildingSpec& Each) { return Each.Name == "trading_post"; });
  REQUIRE(Post != Buildings.Buildings.end());
  const ResourceCounts& Food = Post->Caravan.Food;
  CHECK(std::any_of(Food.begin(), Food.end(), [](int32_t Each) {
    return Each > 0;
  }));
}

TEST_CASE("Caravans - a caravan pays for its food out of its purse when it "
          "sets out, a trip's length and back") {
  TradeWorld World;
  World.Buildings().Buildings[0].Caravan.Food = Rates({{kMeat, 100}});
  const auto [HomeTile, AwayTile] = LandPair(World.G);
  const std::optional<float> Length =
      World.Lengths.Find(World.G, MaskOf(Land()), AwayTile, HomeTile);
  REQUIRE(Length.has_value());
  World.Run();
  REQUIRE_EQ(World.Caravans().size(), 1u);
  CHECK_EQ(World.Caravan().Leg, CaravanLeg::Out);
  CHECK_EQ(World.Caravan().Cargo, 10);
  CHECK_EQ(World.Caravan().Purse,
           50 * kCoin - FoodCost(World.Stock(World.Home),
                                 World.Buildings().Buildings[0].Caravan,
                                 2.f * *Length));
}

TEST_CASE("Caravans - a caravan can be picked, by its blueprint's shape") {
  TradeWorld World;
  World.Run();
  const auto* Pick =
      World.Registry.try_get<SelectableComponent>(World.Caravans().at(0));
  REQUIRE(Pick != nullptr);
  CHECK_EQ(Pick->Radius, 0.01f);
  CHECK_EQ(Pick->Height, 0.02f);
}

TEST_CASE("Caravans - the cities bringing a city goods are named, with what "
          "they carry, by the city they were bought in") {
  TradeWorld World;
  World.Registry.emplace_or_replace<CityNameComponent>(World.Home, "Ashford");
  World.Registry.emplace_or_replace<CityNameComponent>(World.Away, "Brindle");
  CHECK(Sources(World.Registry, World.Away).empty());
  World.Run();
  // bought at home, on the way out to its market
  const std::vector<MarketSource> Coming = Sources(World.Registry, World.Away);
  REQUIRE_EQ(Coming.size(), 1);
  CHECK_EQ(Coming[0].City, "Ashford");
  CHECK_EQ(Coming[0].Amounts[kStone], 10);
  CHECK(Sources(World.Registry, World.Home).empty());
  // on the way back, bought at its market
  World.Caravan().Leg = CaravanLeg::Back;
  World.Caravan().Source = World.Away;
  World.Caravan().Good = kWood;
  World.Caravan().Cargo = 4;
  const std::vector<MarketSource> Back = Sources(World.Registry, World.Home);
  REQUIRE_EQ(Back.size(), 1);
  CHECK_EQ(Back[0].City, "Brindle");
  CHECK_EQ(Back[0].Amounts[kWood], 4);
  CHECK(Sources(World.Registry, World.Away).empty());
  // none for a caravan waiting at home
  World.Caravan().Leg = CaravanLeg::Home;
  CHECK(Sources(World.Registry, World.Home).empty());
}

TEST_CASE("Caravans - one waiting in a city is hidden, and shown while it "
          "walks, the render side told once each way") {
  TradeWorld World;
  World.Run();
  // it set out at once
  CHECK_FALSE(World.Caravan().Hidden);
  World.Arrive(World.Away);
  World.Run();
  CHECK_FALSE(World.Caravan().Hidden);
  // home with nothing worth a trip: it waits out of sight
  World.Stock(World.Home).Stock[kStone] = 0;
  World.Arrive(World.Home);
  World.Caravan().Leg = CaravanLeg::Home;
  World.Caravan().Cargo = 0;
  World.Caravan().Good = kNoGood;
  World.Run();
  CHECK_FALSE(World.Heading());
  CHECK(World.Caravan().Hidden);
  World.Run();
  CHECK(World.Caravan().Hidden);
}

// ------------------------------------------------------------- fleets

TEST_CASE("Caravans - a caravan carries more and costs less to run with "
          "each level, down to a floor, and a level below the first is the "
          "first") {
  CaravanSpec Spec;
  Spec.Capacity = 10;
  Spec.Purse = 100;
  Spec.MinLoad = 3;
  Spec.Growth = 60;
  Spec.Saving = 4;
  CaravanTerms Terms = TermsAt(Spec, 1);
  CHECK_EQ(Terms.Capacity, 10);
  CHECK_EQ(Terms.Purse, 100);
  CHECK_EQ(Terms.MinLoad, 3);
  CHECK_EQ(Terms.Running, 100);
  Terms = TermsAt(Spec, 3);
  CHECK_EQ(Terms.Capacity, 22);
  CHECK_EQ(Terms.Purse, 220);
  CHECK_EQ(Terms.MinLoad, 6);
  CHECK_EQ(Terms.Running, 92);
  CHECK_EQ(TermsAt(Spec, 0).Capacity, 10);
  CHECK_EQ(TermsAt(Spec, -4).Running, 100);
  // running costs stop falling at the floor
  CHECK_EQ(TermsAt(Spec, 100).Running, kRunningFloor);
  // a minimum load that fits the capacity at the first level fits at all
  Spec.MinLoad = 10;
  for (int32_t Level = 1; Level < 20; ++Level) {
    CHECK_LE(TermsAt(Spec, Level).MinLoad, TermsAt(Spec, Level).Capacity);
  }
  // no growth or saving, nothing changes; and none is taken for a negative
  Spec.Growth = Spec.Saving = -5;
  CHECK_EQ(TermsAt(Spec, 9).Capacity, 10);
  CHECK_EQ(TermsAt(Spec, 9).Running, 100);
  // a spec's own running percent is what the first level costs
  Spec.Running = 50;
  CHECK_EQ(TermsAt(Spec, 1).Running, 50);
  Spec.Saving = 10;
  CHECK_EQ(TermsAt(Spec, 3).Running, 40);
  CHECK_EQ(TermsAt(Spec, 100).Running, 25);
}

TEST_CASE("Caravans - a higher level's caravan trades more, for less to run") {
  BuildingSpec Post = PostSpec().Buildings[0];
  Post.Caravan.Growth = 100;
  Post.Caravan.Saving = 10;
  Post.Caravan.Food = Rates({{kMeat, 100}});
  const CityStockComponent Home = Market(5, 100, 0);
  const CityStockComponent Dear = Market(30, 0, 1000);
  ClassCounts Wages{};
  Wages[kPeasants] = 1;
  const std::vector<TradePartner> Partners = {{static_cast<entt::entity>(1),
                                               &Dear, 0.1f}};
  const Trip One = BestTrip(Home, Post, Wages, Partners, 1);
  const Trip Three = BestTrip(Home, Post, Wages, Partners, 3);
  CHECK_EQ(One.Out.Amount, 10);
  CHECK_EQ(Three.Out.Amount, 30);
  CHECK_GT(Three.Earns, One.Earns);
  CHECK_LT(Three.Food, One.Food);
  CHECK_EQ(One.Food, FoodCost(Home, Post.Caravan, 0.2f));
  CHECK_EQ(Three.Food, FoodCost(Home, Post.Caravan, 0.2f, 80));
}

TEST_CASE("Caravans - a post keeps its fleet however many levels it has, "
          "and none until a level is staffed") {
  for (const int32_t Levels : {1, 2, 5}) {
    TradeWorld World;
    World.Buildings().Buildings[0].Caravan.Fleet = 3;
    World.Buildings().Levels[0] = Levels;
    World.Buildings().Staffed[0][kPeasants] = Levels;
    World.Run();
    World.Run();
    CHECK_EQ(World.Caravans().size(), 3u);
    CHECK_EQ(World.Buildings().Caravans[0], 3);
  }
  TradeWorld Empty;
  Empty.Buildings().Buildings[0].Caravan.Fleet = 3;
  Empty.Buildings().Staffed[0] = ClassCounts{};
  Empty.Run();
  CHECK(Empty.Caravans().empty());
}

TEST_CASE("Caravans - a fleet's caravans carry what their post's levels "
          "give them, and a smaller fleet's surplus is paid off at home") {
  TradeWorld World;
  CityBuildingsComponent& Buildings = World.Buildings();
  Buildings.Buildings[0].Caravan.Fleet = 2;
  Buildings.Buildings[0].Caravan.Growth = 100;
  Buildings.Levels[0] = 2;
  Buildings.Staffed[0][kPeasants] = 2;
  World.Stock(World.Home).Stock[kStone] = 100;
  World.Run();
  REQUIRE_EQ(World.Caravans().size(), 2u);
  int32_t Most = 0;
  for (const entt::entity Each : World.Caravans()) {
    Most = std::max(Most, World.Registry.get<CaravanComponent>(Each).Cargo);
  }
  // more than a first level's capacity of 10
  CHECK_GT(Most, 10);
  // each purse is twice a first level's, put in by its owners
  CHECK_EQ(Buildings.Traded[0], -400 * kCoin);
  // a smaller fleet: the idle ones go, the rest stay
  World.Stock(World.Away).Demand[kStone] = 0;
  for (const entt::entity Each : World.Caravans()) {
    World.Registry.get<CaravanComponent>(Each).Leg = CaravanLeg::Home;
    World.Registry.get<CaravanComponent>(Each).Cargo = 0;
    World.Registry.get<CaravanComponent>(Each).Good = kNoGood;
    World.Registry.remove<PathRequestComponent>(Each);
  }
  Buildings.Buildings[0].Caravan.Fleet = 1;
  Buildings.TicksToWork = 1;
  World.Run();
  CHECK_EQ(World.Caravans().size(), 1u);
  CHECK_EQ(Buildings.Caravans[0], 1);
}

TEST_CASE("Caravans - a caravan home between levels has its purse made up or "
          "cut to the new level's, the owners paying or paid the difference") {
  TradeWorld World;
  World.Stock(World.Away).Demand[kStone] = 0;
  World.Run();
  REQUIRE_EQ(World.Caravan().Leg, CaravanLeg::Home);
  CityBuildingsComponent& Buildings = World.Buildings();
  Buildings.Traded[0] = 0;
  Buildings.Buildings[0].Caravan.Growth = 100;
  Buildings.Levels[0] = 3;
  Buildings.Staffed[0][kPeasants] = 3;
  World.Stock(World.Away).Demand[kStone] = 1000;
  Buildings.TicksToWork = 1;
  World.Run();
  REQUIRE_EQ(World.Caravan().Leg, CaravanLeg::Out);
  // 300 coins' purse, the 200 more put in by its owners
  CHECK_EQ(Buildings.Traded[0], -200 * kCoin);
  CHECK_GT(World.Caravan().Cargo, 10);
}

TEST_CASE("Caravans - the game's port has five times a trading post's "
          "capacity at half the running cost, grows a half as much again "
          "a level, and sails about as fast as a caravan walks a road") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const BuildingsSpec& Buildings = Game->Find("city")->Buildings;
  const auto Find = [&Buildings](const char* Name) {
    return std::find_if(Buildings.Buildings.begin(), Buildings.Buildings.end(),
                        [Name](const BuildingSpec& Each) {
                          return Each.Name == Name;
                        });
  };
  const auto Post = Find("trading_post");
  const auto Port = Find("port");
  REQUIRE(Post != Buildings.Buildings.end());
  REQUIRE(Port != Buildings.Buildings.end());
  const CaravanSpec& Land = Post->Caravan;
  const CaravanSpec& Sea = Port->Caravan;
  CHECK_EQ(Land.Fleet, 3);
  CHECK_EQ(Sea.Fleet, 3);
  CHECK_EQ(Sea.Capacity, 5 * Land.Capacity);
  CHECK_EQ(Sea.Purse, 5 * Land.Purse);
  CHECK_EQ(Sea.Running * 2, Land.Running);
  CHECK_EQ(Sea.Growth * 2, Land.Growth * 3);
  CHECK_EQ(Sea.Saving * 2, Land.Saving * 3);
  CHECK_EQ(Sea.Speed, doctest::Approx(Land.Speed / kRoadTravelCost));
  // and at every level the port carries more for less
  for (int32_t Level = 1; Level <= 5; ++Level) {
    CHECK_GE(TermsAt(Sea, Level).Capacity, 5 * TermsAt(Land, Level).Capacity);
    CHECK_LE(TermsAt(Sea, Level).Running, TermsAt(Land, Level).Running / 2);
  }
}
