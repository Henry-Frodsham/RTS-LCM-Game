// Copyright (c) 2026 Henry Frodsham
#include "sim/Pathfinder.h"

#include <algorithm>
#include <deque>
#include <vector>

int Pathfinder::ExpansionsPerSearch(size_t Searches) {
  if (Searches == 0) {
    return kExpansionsPerTick;
  }
  return std::max(kMinExpansionsPerSearch,
                  static_cast<int>(kExpansionsPerTick / Searches));
}

AStarState Pathfinder::BeginSearch(const Globe& G, uint32_t Start,
                                   uint32_t Goal) {
  AStarState State;
  const uint32_t Count = G.GetTileCount();
  if (Start >= Count || Goal >= Count) {
    return State;  // Step() reports Failed immediately for an unset search
  }
  State.Start = Start;
  State.Goal = Goal;
  State.GScore.assign(Count, kUnreached);
  State.CameFrom.assign(Count, InvalidTileID);
  State.Closed.assign(Count, false);

  State.GScore[Start] = 0.f;
  const Vec3 StartPos = G.GetTileSurfacePosition(Start);
  const Vec3 GoalPos = G.GetTileSurfacePosition(Goal);
  State.OpenSet.push(
      AStarNode{Start, kHeuristicWeight * (GoalPos - StartPos).Length()});
  return State;
}

PathStatus Pathfinder::Step(AStarState& State, const Globe& G,
                            BiomeMask Movable, int MaxExpansions) {
  if (State.Start == InvalidTileID || State.Goal == InvalidTileID) {
    return PathStatus::Failed;
  }
  if (State.Start == State.Goal) {
    return PathStatus::Found;
  }

  const Vec3 GoalPos = G.GetTileSurfacePosition(State.Goal);

  int Expansions = 0;
  while (Expansions < MaxExpansions) {
    if (State.OpenSet.empty()) {
      return PathStatus::Failed;
    }

    const AStarNode Current = State.OpenSet.top();
    State.OpenSet.pop();

    // entries go stale when a cheaper route to the same tile is found later;
    // rather than support a decrease-key we just push a new entry and skip
    // the old one here for free (doesn't count against the tick budget)
    if (State.Closed[Current.TileID]) {
      continue;
    }
    State.Closed[Current.TileID] = true;
    ++Expansions;

    if (Current.TileID == State.Goal) {
      return PathStatus::Found;
    }

    const Tile& CurrentTile = G.GetTile(Current.TileID);
    const Vec3 CurrentPos = G.GetTileSurfacePosition(Current.TileID);
    const float CurrentG = State.GScore[Current.TileID];

    for (uint8_t i = 0; i < CurrentTile.GetNeighborCount(); ++i) {
      const uint32_t NeighborID = CurrentTile.GetNeighbor(i);
      if (State.Closed[NeighborID] ||
          !MaskAllows(Movable, G.GetTile(NeighborID).GetBiome())) {
        continue;
      }

      // a step costs its length times the cost of the tile it enters, the
      // same rule WorldManager::AdvanceMovingEntities walks by
      const Vec3 NeighborPos = G.GetTileSurfacePosition(NeighborID);
      const float TentativeG =
          CurrentG + (NeighborPos - CurrentPos).Length() *
                         BiomeTravelCost(G.GetTile(NeighborID).GetBiome());
      if (TentativeG >= State.GScore[NeighborID]) {
        continue;  // not an improvement over a route already known
      }

      State.GScore[NeighborID] = TentativeG;
      State.CameFrom[NeighborID] = Current.TileID;

      const float Heuristic = (GoalPos - NeighborPos).Length();
      State.OpenSet.push(
          AStarNode{NeighborID, TentativeG + kHeuristicWeight * Heuristic});
    }
  }

  return PathStatus::InProgress;
}

std::deque<uint32_t> Pathfinder::ReconstructPath(const AStarState& State) {
  std::deque<uint32_t> Path;
  if (State.Start == InvalidTileID || State.Goal == InvalidTileID) {
    return Path;
  }

  uint32_t Current = State.Goal;
  while (Current != State.Start) {
    Path.push_front(Current);
    Current = State.CameFrom[Current];
    if (Current == InvalidTileID) {
      Path.clear();  // broken chain - shouldn't happen after a Found result
      break;
    }
  }
  return Path;
}

std::vector<uint32_t> Pathfinder::LabelRegions(const Globe& G,
                                               BiomeMask Movable) {
  const uint32_t Count = G.GetTileCount();
  std::vector<uint32_t> Labels(Count, kNoRegion);
  std::vector<uint32_t> Stack;
  uint32_t NextLabel = 0;

  for (uint32_t Seed = 0; Seed < Count; ++Seed) {
    if (Labels[Seed] != kNoRegion ||
        !MaskAllows(Movable, G.GetTile(Seed).GetBiome())) {
      continue;
    }
    Labels[Seed] = NextLabel;
    Stack.push_back(Seed);
    while (!Stack.empty()) {
      const Tile& T = G.GetTile(Stack.back());
      Stack.pop_back();
      for (uint8_t i = 0; i < T.GetNeighborCount(); ++i) {
        const uint32_t N = T.GetNeighbor(i);
        if (Labels[N] == kNoRegion &&
            MaskAllows(Movable, G.GetTile(N).GetBiome())) {
          Labels[N] = NextLabel;
          Stack.push_back(N);
        }
      }
    }
    ++NextLabel;
  }
  return Labels;
}

bool Pathfinder::MayConnect(const std::vector<uint32_t>& Regions,
                            uint32_t Start, uint32_t Goal) {
  if (Start == Goal || Start >= Regions.size() || Goal >= Regions.size()) {
    return true;  // nothing to rule out; Step() has the final say
  }
  if (Regions[Goal] == kNoRegion) {
    return false;
  }
  // a unit standing on ground it can't walk may still step off it onto any
  // neighbouring region, so only a labelled start rules anything out
  return Regions[Start] == kNoRegion || Regions[Start] == Regions[Goal];
}

const std::vector<uint32_t>& Pathfinder::RegionCache::Get(const Globe& G,
                                                          BiomeMask Movable) {
  auto Found = Labels.find(Movable);
  if (Found == Labels.end()) {
    Found = Labels.emplace(Movable, LabelRegions(G, Movable)).first;
  }
  return Found->second;
}
