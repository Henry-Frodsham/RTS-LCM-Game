// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cstdint>
#include <utility>
#include <vector>

#include <entt/entt.hpp>

#include "DetachedRenderQueue.h"
#include "TestGlobe.h"
#include "TestResources.h"
#include "sim/Caravans.h"
#include "sim/CityBuildings.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/Pathfinder.h"
#include "sim/Roads.h"
#include "sim/TransformComponent.h"
#include "sim/TraversalComponents.h"

// ports: trading buildings whose ships make the caravans' round trips over
// the sea, from an anchorage beside each city

namespace {
constexpr auto kPeasants = static_cast<std::size_t>(SocialClass::Peasants);
constexpr int32_t kPlayer = 1;
constexpr int64_t kCoin = kMoneyPerCoin;

const BiomeMask kSea = BiomeBit(BiomeType::Ocean);
BiomeMask LandMask() {
  return BiomeMaskOf({BiomeType::Desert, BiomeType::Forest, BiomeType::Plains,
                      BiomeType::Tundra, BiomeType::Ice});
}
const BiomeMask kLand = LandMask();

bool IsLand(const Globe& G, uint32_t Tile) {
  return MaskAllows(kLand, G.GetTile(Tile).GetBiome());
}

// a land tile with sea beside it, and the one with Anchor in the same sea
// that has its own anchorage
std::pair<uint32_t, uint32_t> Harbours(const Globe& G) {
  const std::vector<uint32_t> Seas = Pathfinder::LabelRegions(G, kSea);
  uint32_t First = InvalidTileID;
  uint32_t Sea = 0;
  for (uint32_t t = 0; t < G.GetTileCount(); ++t) {
    if (!IsLand(G, t)) continue;
    const uint32_t Dock = Pathfinder::Landing(G, kSea, t);
    if (Dock == InvalidTileID) continue;
    if (First == InvalidTileID) {
      First = t;
      Sea = Seas[Dock];
    } else if (Seas[Dock] == Sea &&
               Dock != Pathfinder::Landing(G, kSea, First)) {
      return {First, t};
    }
  }
  return {InvalidTileID, InvalidTileID};
}

// a land tile with no sea beside it
uint32_t Inland(const Globe& G) {
  for (uint32_t t = 0; t < G.GetTileCount(); ++t) {
    if (IsLand(G, t) && Pathfinder::Landing(G, kSea, t) == InvalidTileID) {
      return t;
    }
  }
  return InvalidTileID;
}

CityStockComponent Market(int32_t Price, int32_t Stone, int32_t Wanted) {
  CityStockComponent Stock = StartingStock(TestGoods());
  Stock.Prices[kStone] = Price;
  Stock.Stock[kStone] = Stone;
  Stock.Demand[kStone] = Wanted;
  return Stock;
}

// a port of one level, a worker each, its one ship carrying 30
BuildingsSpec PortSpec() {
  BuildingSpec Port;
  Port.Name = Port.Label = "port";
  Port.Staff[kPeasants] = 1;
  Port.Levels = 1;
  Port.HasLevels = true;
  Port.PerMinute = Port.Inputs = Port.Upkeep = Rates();
  Port.Caravan = {30, 100, 0.5f, "unit.gltf", {BiomeType::Ocean}, 0.01f,
                  0.02f};
  Port.Caravan.Fleet = 1;
  BuildingsSpec Spec;
  Spec.Buildings = {Port};
  return Spec;
}

// a home city with a port selling cheap stone, and Away, the same player's
// market wanting it, each on the tile given
struct SeaWorld {
  const Globe& G = TestGlobe();
  Pathfinder::RegionCache Regions;
  TripLengths Lengths;
  DetachedRenderQueue Render;
  entt::registry Registry;
  entt::entity Home = entt::null;
  entt::entity Away = entt::null;
  uint32_t HomeTile;
  uint32_t AwayTile;

  SeaWorld(uint32_t HomeAt, uint32_t AwayAt)
      : HomeTile(HomeAt), AwayTile(AwayAt) {
    REQUIRE_NE(HomeTile, InvalidTileID);
    REQUIRE_NE(AwayTile, InvalidTileID);
    Home = City(HomeTile, Market(5, 100, 0), PortSpec());
    Away = City(AwayTile, Market(30, 0, 1000), BuildingsSpec{});
  }

  entt::entity City(uint32_t Tile, CityStockComponent Stock,
                    const BuildingsSpec& Spec) {
    const entt::entity Entity = Registry.create();
    Registry.emplace<TransformComponent>(Entity,
                                         G.GetTileSurfacePosition(Tile),
                                         G.GetTileSurfaceNormal(Tile));
    Registry.emplace<OwnershipComponent>(Entity, kPlayer);
    CityPopulationComponent People;
    People.Heads[kPeasants] = 5;
    People.Wages[kPeasants] = 1;
    Registry.emplace<CityPopulationComponent>(Entity, People);
    Registry.emplace<CityStockComponent>(Entity, std::move(Stock));
    CityBuildingsComponent Buildings = StartingBuildings(Spec, {});
    FillBuildings(&Buildings, People.Heads);
    Buildings.TicksToWork = 1;
    Registry.emplace<CityBuildingsComponent>(Entity, std::move(Buildings));
    return Entity;
  }

  // ticks until the ways between the anchorages are found, as a few would
  void FindWays() {
    const uint32_t From = Pathfinder::Landing(G, kSea, AwayTile);
    const uint32_t To = Pathfinder::Landing(G, kSea, HomeTile);
    while (!Lengths.Find(G, kSea, From, To) ||
           !Lengths.Find(G, kSea, To, From)) {
      Lengths.Advance(G);
    }
  }
  void Run() {
    RunCaravans(&Registry, &Render.Queue, &G, &Regions, &Lengths);
  }
  entt::entity Ship() {
    auto View = Registry.view<CaravanComponent>();
    REQUIRE_EQ(View.size(), 1u);
    return *View.begin();
  }
  CaravanComponent& Caravan() { return Registry.get<CaravanComponent>(Ship()); }
  // the ship's way finished, where it stands being tile Tile
  void Arrive(uint32_t Tile) {
    Registry.remove<PathRequestComponent>(Ship());
    Registry.get<TransformComponent>(Ship()).Position =
        G.GetTileSurfacePosition(Tile);
  }
};
}  // namespace

TEST_CASE("Landing - a mover meets a city on its own tile if it can stand "
          "there, or else at its lowest-numbered neighbour it can, as a ship "
          "anchors off a port") {
  const Globe& G = TestGlobe();
  const auto [Port, Other] = Harbours(G);
  REQUIRE_NE(Port, InvalidTileID);
  CHECK_EQ(Pathfinder::Landing(G, kLand, Port), Port);
  const uint32_t Dock = Pathfinder::Landing(G, kSea, Port);
  REQUIRE_NE(Dock, InvalidTileID);
  CHECK_EQ(G.GetTile(Dock).GetBiome(), BiomeType::Ocean);
  // beside the port, and the lowest of the sea tiles that are
  for (uint8_t i = 0; i < G.GetTile(Port).GetNeighborCount(); ++i) {
    const uint32_t Next = G.GetTile(Port).GetNeighbor(i);
    if (G.GetTile(Next).GetBiome() == BiomeType::Ocean) {
      CHECK_LE(Dock, Next);
    }
  }
  // the sea's own tile is its own landing
  CHECK_EQ(Pathfinder::Landing(G, kSea, Dock), Dock);
  // no mover can stand nowhere, or off the globe
  CHECK_EQ(Pathfinder::Landing(G, 0, Port), InvalidTileID);
  CHECK_EQ(Pathfinder::Landing(G, kSea, InvalidTileID), InvalidTileID);
  const uint32_t Far = Inland(G);
  if (Far != InvalidTileID) {
    CHECK_EQ(Pathfinder::Landing(G, kSea, Far), InvalidTileID);
  }
}

TEST_CASE("Ports - a ship sets out for the anchorage of the market it sells "
          "best at, sells there, and comes home to the port's anchorage to "
          "pay its owners") {
  const Globe& G = TestGlobe();
  const auto [HomeTile, AwayTile] = Harbours(G);
  REQUIRE_NE(HomeTile, InvalidTileID);
  SeaWorld World(HomeTile, AwayTile);
  World.FindWays();
  const uint32_t AwayDock = Pathfinder::Landing(G, kSea, AwayTile);
  const uint32_t HomeDock = Pathfinder::Landing(G, kSea, HomeTile);

  World.Run();
  REQUIRE_EQ(World.Caravan().Leg, CaravanLeg::Out);
  CHECK_EQ(World.Caravan().Market, World.Away);
  // more than a trading post's caravan carries
  const int32_t Cargo = World.Caravan().Cargo;
  CHECK_GT(Cargo, 10);
  CHECK_LE(Cargo, 30);
  const auto& Heading = World.Registry.get<PathRequestComponent>(World.Ship());
  CHECK_EQ(Heading.GoalTile, AwayDock);
  CHECK_EQ(G.GetTile(Heading.GoalTile).GetBiome(), BiomeType::Ocean);

  // at its market's anchorage it has arrived, though not on the city's tile
  World.Arrive(AwayDock);
  World.Run();
  CHECK_EQ(World.Registry.get<CityStockComponent>(World.Away).Stock[kStone],
           Cargo);
  REQUIRE_EQ(World.Caravan().Leg, CaravanLeg::Back);
  CHECK_EQ(World.Registry.get<PathRequestComponent>(World.Ship()).GoalTile,
           HomeDock);

  World.Arrive(HomeDock);
  World.Registry.get<CityBuildingsComponent>(World.Home).Traded[0] = 0;
  World.Registry.get<CityBuildingsComponent>(World.Home).TicksToWork = 2;
  World.Run();
  CHECK_EQ(World.Caravan().Leg, CaravanLeg::Home);
  CHECK_EQ(World.Caravan().Purse, 100 * kCoin);
  CHECK_GT(World.Registry.get<CityBuildingsComponent>(World.Home).Traded[0],
           0);
  CHECK_FALSE(World.Registry.all_of<PathRequestComponent>(World.Ship()));
}

TEST_CASE("Ports - a ship trades with no city it can't anchor beside") {
  const Globe& G = TestGlobe();
  const auto [HomeTile, Unused] = Harbours(G);
  REQUIRE_NE(HomeTile, InvalidTileID);
  const uint32_t Far = Inland(G);
  if (Far == InvalidTileID) return;  // every land tile of this globe is coastal
  SeaWorld World(HomeTile, Far);
  World.Run();
  REQUIRE_EQ(World.Caravan().Leg, CaravanLeg::Home);
  CHECK_FALSE(World.Registry.all_of<PathRequestComponent>(World.Ship()));
  CHECK_EQ(World.Registry.get<CityBuildingsComponent>(World.Home).TradeWorth[0],
           0);
}
