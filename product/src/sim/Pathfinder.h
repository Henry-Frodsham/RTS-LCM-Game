// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <queue>
#include <unordered_map>
#include <vector>

#include "sim/Biome.h"
#include "sim/Globe.h"

// incremental (budgeted) weighted A* over a Globe's tile adjacency graph
// deliberately decoupled from any ECS component - callers hand in the
// traversable-biome mask directly, so this stays pure graph/geometry logic
// that a component (see PathRequestComponent in TraversalComponents.h) can
// hold as resumable state across ticks

enum class PathStatus { InProgress, Found, Failed };

struct AStarNode {
  uint32_t TileID;
  float FScore;
};

struct AStarNodeCompare {
  // std::priority_queue is a max-heap by default, so invert the comparison
  // to get the lowest FScore out first. ties go to the lower tile: MSVC's
  // and libstdc++'s heaps pop equal nodes in different orders, which would
  // give each platform its own path and desync a lockstep match
  bool operator()(const AStarNode& A, const AStarNode& B) const {
    if (A.FScore != B.FScore) {
      return A.FScore > B.FScore;
    }
    return A.TileID > B.TileID;
  }
};

// resumable working memory for a single in-progress search. the per-tile
// vectors are indexed by tile ID and sized to the globe by BeginSearch
struct AStarState {
  uint32_t Start = InvalidTileID;
  uint32_t Goal = InvalidTileID;
  std::priority_queue<AStarNode, std::vector<AStarNode>, AStarNodeCompare>
      OpenSet;
  std::vector<float> GScore;  // kUnreached until a route is known
  std::vector<uint32_t> CameFrom;
  std::vector<bool> Closed;
};

namespace Pathfinder {

constexpr float kUnreached = 3.4e38f;

// region label of a tile the mover can't stand on
constexpr uint32_t kNoRegion = UINT32_MAX;

// the heuristic is scaled by this. above 1 the search heads for the goal
// and expands far fewer tiles, for a path at most this many times longer
// than the shortest (in practice within a few percent)
constexpr float kHeuristicWeight = 2.f;

// node expansions shared by every search of one kind each tick, and the
// least any one search gets however many are running
constexpr int kExpansionsPerTick = 4096;
constexpr int kMinExpansionsPerSearch = 64;

// each search's share of kExpansionsPerTick when Searches are running
int ExpansionsPerSearch(size_t Searches);

AStarState BeginSearch(const Globe& G, uint32_t Start, uint32_t Goal);

// expands at most MaxExpansions nodes from State's open set. Safe to call
// again on the same State next tick if it returns InProgress
PathStatus Step(AStarState& State, const Globe& G, BiomeMask Movable,
                int MaxExpansions);

// only valid to call after Step() has returned PathStatus::Found
// returns the tile path from Start to Goal, exclusive of Start
std::deque<uint32_t> ReconstructPath(const AStarState& State);

// labels every tile by which connected patch of Movable ground it is in,
// kNoRegion for a tile Movable excludes
std::vector<uint32_t> LabelRegions(const Globe& G, BiomeMask Movable);

// false only when Regions shows Goal can't be reached from Start, so a
// search that would fail can be failed without exploring a continent
bool MayConnect(const std::vector<uint32_t>& Regions, uint32_t Start,
                uint32_t Goal);

// LabelRegions per movement mask, built the first time each is asked for.
// Clear() when the globe changes
class RegionCache {
 public:
  const std::vector<uint32_t>& Get(const Globe& G, BiomeMask Movable);
  void Clear() { Labels.clear(); }

 private:
  std::unordered_map<BiomeMask, std::vector<uint32_t>> Labels;
};

}  // namespace Pathfinder
