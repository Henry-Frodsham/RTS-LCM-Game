// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <cstdint>
#include <deque>
#include <queue>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "sim/Biome.h"
#include "sim/Globe.h"
#include "sim/Roads.h"

// incremental (budgeted) weighted A* over a Globe's tile adjacency graph
// deliberately decoupled from any ECS component - callers hand in the
// traversable-biome mask directly, so this stays pure graph/geometry logic
// that a component (see PathRequestComponent in TraversalComponents.h) can
// hold as resumable state across ticks.
//
// a search runs backwards, from the goal out towards the tiles routes are
// wanted from (its starts), so one search serves every unit sent to the same
// goal: each start it reaches has its route, read back along the tree the
// search grew. a group order used to run one search per unit, each with
// arrays the size of the globe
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

// what a search knows about one tile it has touched
struct AStarTileRecord {
  float GScore;    // cost of the best known route from here to the goal
  uint32_t Next;   // the next tile along that route, InvalidTileID at the goal
  bool Closed = false;
};

// resumable working memory for one in-progress search. it holds only the
// tiles the search has touched, so starting one costs nothing per tile
struct AStarState {
  // the first start, which the search heads for and ReconstructPath(State)
  // reads from
  uint32_t Start = InvalidTileID;
  uint32_t Goal = InvalidTileID;
  std::priority_queue<AStarNode, std::vector<AStarNode>, AStarNodeCompare>
      OpenSet;
  std::unordered_map<uint32_t, AStarTileRecord> Tiles;
  // starts whose route is wanted and not yet found. Step returns Found once
  // this is empty
  std::unordered_set<uint32_t> Waiting;
  // where the heuristic measures to: the first start's position
  Vec3 Aim;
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
// least any one search is given when it is stepped
constexpr int kExpansionsPerTick = 4096;
constexpr int kMinExpansionsPerSearch = 64;

// each stepped search's share of kExpansionsPerTick when Searches are running
int ExpansionsPerSearch(size_t Searches);

// how many of Searches can be stepped in one tick, each with its
// ExpansionsPerSearch share, without the tick's total going over
// kExpansionsPerTick. the rest wait their turn (the caller rotates)
size_t SearchesPerTick(size_t Searches);

// a search for the route from Start to Goal. more starts can be added to it
// (Want), and it heads for this first one
AStarState BeginSearch(const Globe& G, uint32_t Start, uint32_t Goal);

// asks State for the route from Start too, for a unit that walks Movable
// (the mask the search is stepped with, and Roads, if any). nothing if the
// route is already known, or Start isn't a tile of G
void Want(AStarState& State, const Globe& G, BiomeMask Movable,
          uint32_t Start, const RoadMap* Roads = nullptr);

// whether State knows the route from Start, which ReconstructPath gives
bool Reached(const AStarState& State, uint32_t Start);

// expands at most MaxExpansions nodes from State's open set: Found once every
// wanted start is reached, Failed once the search has run out of tiles with
// some still waiting. a step onto a road tile of Roads costs less
// (TravelCost). Safe to call again on the same State next tick if it
// returns InProgress
PathStatus Step(AStarState& State, const Globe& G, BiomeMask Movable,
                int MaxExpansions, const RoadMap* Roads = nullptr);

// the tile path from From to the goal, exclusive of From: empty for the
// goal itself, or a start Reached says isn't known
std::deque<uint32_t> ReconstructPath(const AStarState& State, uint32_t From);
// the same from the search's first start
std::deque<uint32_t> ReconstructPath(const AStarState& State);

// where a mover of Movable meets a settlement standing on TileID: TileID itself
// if it can stand there, otherwise the lowest-numbered of its neighbours it
// can, as a ship anchors off a port. InvalidTileID if there is none
uint32_t Landing(const Globe& G, BiomeMask Movable, uint32_t TileID);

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
