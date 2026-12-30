// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "sim/Biome.h"

class Globe;
struct CityBuildingsComponent;
struct CityStockComponent;
namespace Pathfinder {
class RegionCache;
}

// roads (docs/CityEconomy.md, milestone 2b): the player marks a route from
// one of their cities to a tile, and the city's construction builds it tile
// by tile, from treasury money (paid as it is ordered), stone from its stock
// and construction points, in its one line. a road tile makes whatever walks
// it quicker, caravans and units alike

// how much a step onto a road tile costs against the same step onto bare
// ground: a mover's speed is divided by the cost, so a road doubles it. kept
// in code, like BiomeTravelCost, so every machine in a lockstep match agrees
inline constexpr float kRoadTravelCost = 0.5f;

// what stepping onto a tile of Biome costs, Road if it has one
constexpr float TravelCost(BiomeType Biome, bool Road) {
  return Road ? BiomeTravelCost(Biome) * kRoadTravelCost
              : BiomeTravelCost(Biome);
}

// the mask of the biomes in Biomes
BiomeMask BiomeMaskOf(const std::vector<BiomeType>& Biomes);

// the tiles with a road on them, in the registry's context (so every
// lockstep peer agrees on it, StateHash.cpp). each is built once
class RoadMap {
 public:
  // false for a tile with none, and for one past the globe
  bool Has(uint32_t Tile) const { return Tile < Built.size() && Built[Tile]; }
  // lays a road on Tile. false, changing nothing, if there is one already
  bool Add(uint32_t Tile);
  // the tiles with roads, in the order they were built
  const std::vector<uint32_t>& Tiles() const { return Order; }
  // how many times the map has changed, so a cache of what depends on it can
  // tell when to be cleared
  uint64_t Changes() const { return Count; }
  // takes every road away: the game they were built in is over
  void Clear();

 private:
  std::vector<uint8_t> Built;
  std::vector<uint32_t> Order;
  uint64_t Count = 0;
};

// the roads of the registry's map, made if there is none yet
RoadMap& RoadsOf(entt::registry* Registry);
// the map if it has been made, otherwise null: nothing has built a road
const RoadMap* FindRoads(const entt::registry& Registry);

// what a city can build roads from, as its blueprint gives it: each tile
// takes Points of construction and Units of the good called Good from its
// stock, and costs its owner Cost coins if the city has no constructors to
// price it (ConstructionPrice). a road may cross Biomes. none without Points
struct RoadSpec {
  int32_t Points = 0;
  int64_t Cost = 0;
  std::string Good;
  int32_t Units = 0;
  std::vector<BiomeType> Biomes;
  bool operator==(const RoadSpec&) const = default;
  bool Enabled() const { return Points > 0; }
};

// a road a city has been asked for and not finished: the tiles of its Path
// from the city, Next the first not yet laid, and the construction done
// towards it, kWorkPerUnit a point. it joined the city's line (CityProjects
// Component) as Ticket
struct RoadOrder {
  int64_t Ticket = 0;
  uint32_t From = 0;
  std::vector<uint32_t> Path;
  std::size_t Next = 0;
  int64_t Done = 0;
  // the last tile of the other half of a shared road (SplitRoad), which this
  // half's last tile is linked to once both have a road
  bool Joins = false;
  uint32_t Join = 0;
  bool operator==(const RoadOrder&) const = default;
};

struct CityRoadsComponent {
  RoadSpec Spec;
  // in the order they were asked for, the first being built
  std::vector<RoadOrder> Orders;

  // how many tiles of its orders are still to lay, counting those where a
  // road is already, which cost nothing
  std::size_t Remaining() const;
};

// the most node expansions finding a road's route may take: it is found at
// once, as a player gives the order, so it is capped rather than budgeted a
// tick at a time
inline constexpr int kRoadSearchExpansions = 20000;

struct AStarState;  // sim/Pathfinder.h

// a search for the way PlanRoad finds, for a caller that steps it a budget at
// a time, or none where PlanRoad would find none without looking
std::optional<AStarState> BeginRoadSearch(const Globe& G,
                                          Pathfinder::RegionCache* Regions,
                                          BiomeMask Mask, uint32_t From,
                                          uint32_t To);

// the way from tile From to tile To over ground of Mask, the tiles after
// From in order, empty for none: From == To, ground Mask doesn't cross, or no
// way within kRoadSearchExpansions. it favours the roads Roads has
std::vector<uint32_t> PlanRoad(const Globe& G, Pathfinder::RegionCache* Regions,
                               const RoadMap* Roads, BiomeMask Mask,
                               uint32_t From, uint32_t To);

// how near a road's end, as a share of the globe's radius, must be to a city
// of the player's for the road to go to the city, and to a village of theirs,
// which has a shorter reach so ground beside it can still be picked
inline constexpr float kRoadSnapFraction = 0.06f;
inline constexpr float kRoadVillageSnapFraction = 0.03f;

// a road Path (the tiles after its start) that ends at a city, shared by the
// city it starts from and the one it ends at: each lays half of the tiles
// between the cities, working towards each other. Near is the first half in
// order, Far the second, from the end city back (the end city's own tile is
// left unlaid, as the start's is). the middle tile of an odd count goes to
// either city, by a hash of the tile. a road of fewer than three tiles is
// Near's alone
struct RoadSplit {
  std::vector<uint32_t> Near;
  std::vector<uint32_t> Far;
};
RoadSplit SplitRoad(const std::vector<uint32_t>& Path);

// how many of Path's tiles have no road yet
std::size_t NewTiles(const RoadMap* Roads, const std::vector<uint32_t>& Path);

// a stretch of road just laid, from the tile before to the one built
struct RoadSegment {
  uint32_t From = 0;
  uint32_t To = 0;
  bool operator==(const RoadSegment&) const = default;
};

// a segment laid by City's construction (AdvanceCityProjects)
struct RoadLaid {
  entt::entity City = entt::null;
  RoadSegment Segment;
  bool operator==(const RoadLaid&) const = default;
};

// puts what City's construction has done (Buildings->Built) towards its
// first road order, laying each tile once its points are done and its stone
// is in Stock: a tile that has a road already is passed for nothing, and
// with no stone, the points wait. an order that has laid its last tile ends.
// the segments laid, in order
std::vector<RoadSegment> BuildRoad(RoadMap* Roads, CityRoadsComponent* City,
                                   CityBuildingsComponent* Buildings,
                                   CityStockComponent* Stock);
