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

size_t Pathfinder::SearchesPerTick(size_t Searches) {
  return std::min(Searches, static_cast<size_t>(
                                kExpansionsPerTick /
                                ExpansionsPerSearch(Searches)));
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
  State.Aim = G.GetTileSurfacePosition(Start);
  State.Tiles[Goal] = AStarTileRecord{0.f, InvalidTileID};
  State.OpenSet.push(AStarNode{
      Goal, kHeuristicWeight *
                (State.Aim - G.GetTileSurfacePosition(Goal)).Length()});
  State.Waiting.insert(Start);
  return State;
}

void Pathfinder::Want(AStarState& State, const Globe& G, BiomeMask Movable,
                      uint32_t Start, const RoadMap* Roads) {
  if (State.Goal == InvalidTileID || Start >= G.GetTileCount() ||
      Reached(State, Start)) {
    return;
  }
  // a start on ground the unit can't walk is only ever a route's first
  // tile, and Step doesn't queue such tiles unless they're waiting. so if
  // the search has already been past it, its route is the best step onto a
  // tile the search has finished with
  if (!MaskAllows(Movable, G.GetTile(Start).GetBiome())) {
    const Tile& StartTile = G.GetTile(Start);
    const Vec3 StartPos = G.GetTileSurfacePosition(Start);
    AStarTileRecord Best{kUnreached, InvalidTileID, true};
    for (uint8_t i = 0; i < StartTile.GetNeighborCount(); ++i) {
      const uint32_t NeighborID = StartTile.GetNeighbor(i);
      const auto Neighbor = State.Tiles.find(NeighborID);
      const BiomeType Biome = G.GetTile(NeighborID).GetBiome();
      if (Neighbor == State.Tiles.end() || !Neighbor->second.Closed ||
          !MaskAllows(Movable, Biome)) {
        continue;
      }
      const float Cost =
          Neighbor->second.GScore +
          (G.GetTileSurfacePosition(NeighborID) - StartPos).Length() *
              TravelCost(Biome, Roads != nullptr && Roads->Has(NeighborID));
      if (Cost < Best.GScore) {
        Best = AStarTileRecord{Cost, NeighborID, true};
      }
    }
    if (Best.Next != InvalidTileID) {
      State.Tiles[Start] = Best;
      return;
    }
  }
  State.Waiting.insert(Start);
}

bool Pathfinder::Reached(const AStarState& State, uint32_t Start) {
  const auto Found = State.Tiles.find(Start);
  return Found != State.Tiles.end() && Found->second.Closed;
}

PathStatus Pathfinder::Step(AStarState& State, const Globe& G,
                            BiomeMask Movable, int MaxExpansions,
                            const RoadMap* Roads) {
  if (State.Start == InvalidTileID || State.Goal == InvalidTileID) {
    return PathStatus::Failed;
  }

  int Expansions = 0;
  while (!State.Waiting.empty()) {
    if (State.OpenSet.empty()) {
      return PathStatus::Failed;
    }
    if (Expansions >= MaxExpansions) {
      return PathStatus::InProgress;
    }

    const AStarNode Current = State.OpenSet.top();
    State.OpenSet.pop();

    // entries go stale when a cheaper route to the same tile is found later;
    // rather than support a decrease-key we just push a new entry and skip
    // the old one here for free (doesn't count against the tick budget)
    AStarTileRecord& Record = State.Tiles[Current.TileID];
    if (Record.Closed) {
      continue;
    }
    Record.Closed = true;
    ++Expansions;
    State.Waiting.erase(Current.TileID);

    // a unit can step off ground it can't walk, so a route may begin on such
    // a tile, but never pass through one. the goal has to be walkable too
    const Tile& CurrentTile = G.GetTile(Current.TileID);
    if (!MaskAllows(Movable, CurrentTile.GetBiome())) {
      continue;
    }

    // a step costs its length times the cost of the tile it enters, the
    // same rule WorldManager::AdvanceMovingEntities walks by. the search
    // runs backwards, so the tile entered is Current
    const Vec3 CurrentPos = G.GetTileSurfacePosition(Current.TileID);
    const float EnterCost =
        TravelCost(CurrentTile.GetBiome(),
                   Roads != nullptr && Roads->Has(Current.TileID));
    const float CurrentG = Record.GScore;
    // a road step is cheaper than the heuristic's bare-ground estimate. with
    // roads about, scale it to the cheapest step, or the search heads straight
    // for the goal and never detours onto a road
    const float Weight = Roads != nullptr && !Roads->Tiles().empty()
                             ? kHeuristicWeight * kRoadTravelCost
                             : kHeuristicWeight;

    for (uint8_t i = 0; i < CurrentTile.GetNeighborCount(); ++i) {
      const uint32_t NeighborID = CurrentTile.GetNeighbor(i);
      // a tile that can't be walked is no use unless a route starts there
      if (!MaskAllows(Movable, G.GetTile(NeighborID).GetBiome()) &&
          !State.Waiting.count(NeighborID)) {
        continue;
      }
      const Vec3 NeighborPos = G.GetTileSurfacePosition(NeighborID);
      const float TentativeG =
          CurrentG + (NeighborPos - CurrentPos).Length() * EnterCost;

      auto [Neighbor, Added] = State.Tiles.try_emplace(
          NeighborID, AStarTileRecord{kUnreached, InvalidTileID});
      if (Neighbor->second.Closed || TentativeG >= Neighbor->second.GScore) {
        continue;  // not an improvement over a route already known
      }
      Neighbor->second.GScore = TentativeG;
      Neighbor->second.Next = Current.TileID;

      const float Heuristic = (State.Aim - NeighborPos).Length();
      State.OpenSet.push(
          AStarNode{NeighborID, TentativeG + Weight * Heuristic});
    }
  }

  return PathStatus::Found;
}

std::deque<uint32_t> Pathfinder::ReconstructPath(const AStarState& State,
                                                 uint32_t From) {
  std::deque<uint32_t> Path;
  if (!Reached(State, From)) {
    return Path;
  }
  // a closed tile's chain always ends at the goal
  for (uint32_t T = State.Tiles.at(From).Next; T != InvalidTileID;
       T = State.Tiles.at(T).Next) {
    Path.push_back(T);
  }
  return Path;
}

std::deque<uint32_t> Pathfinder::ReconstructPath(const AStarState& State) {
  return ReconstructPath(State, State.Start);
}

uint32_t Pathfinder::Landing(const Globe& G, BiomeMask Movable,
                             uint32_t TileID) {
  if (TileID >= G.GetTileCount()) {
    return InvalidTileID;
  }
  const Tile& Here = G.GetTile(TileID);
  if (MaskAllows(Movable, Here.GetBiome())) {
    return TileID;
  }
  uint32_t Best = InvalidTileID;
  for (uint8_t i = 0; i < Here.GetNeighborCount(); ++i) {
    const uint32_t Neighbor = Here.GetNeighbor(i);
    if (Neighbor < Best &&
        MaskAllows(Movable, G.GetTile(Neighbor).GetBiome())) {
      Best = Neighbor;
    }
  }
  return Best;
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
