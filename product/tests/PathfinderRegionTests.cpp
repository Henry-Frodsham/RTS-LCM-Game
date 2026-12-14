// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cmath>
#include <deque>
#include <functional>
#include <queue>
#include <utility>
#include <vector>

#include "sim/Globe.h"
#include "sim/Pathfinder.h"
#include "sim/TraversalComponents.h"

namespace {

constexpr BiomeMask kPlainsOnly = BiomeBit(BiomeType::Plains);

Globe MakeUniformGlobe(unsigned int Freq) {
  Globe G;
  G.Generate(Freq, 1);
  for (uint32_t i = 0; i < G.GetTileCount(); ++i) {
    G.GetTile(i).SetBiome(BiomeType::Plains);
  }
  return G;
}

// plains everywhere but an ocean band round the equator, which leaves the
// north and south as two separate landmasses
Globe MakeTwoContinentGlobe() {
  Globe G = MakeUniformGlobe(4);
  for (uint32_t i = 0; i < G.GetTileCount(); ++i) {
    if (std::abs(G.GetTile(i).GetCenter().y) < 0.3f) {
      G.GetTile(i).SetBiome(BiomeType::Ocean);
    }
  }
  return G;
}

// the tile furthest along +y or -y, so always well inside one continent
uint32_t PoleTile(const Globe& G, bool North) {
  uint32_t Best = 0;
  for (uint32_t i = 1; i < G.GetTileCount(); ++i) {
    const float Y = G.GetTile(i).GetCenter().y;
    const float BestY = G.GetTile(Best).GetCenter().y;
    if (North ? Y > BestY : Y < BestY) {
      Best = i;
    }
  }
  return Best;
}

std::deque<uint32_t> Solve(const Globe& G, uint32_t Start, uint32_t Goal,
                           int Budget) {
  AStarState State = Pathfinder::BeginSearch(G, Start, Goal);
  PathStatus Status = PathStatus::InProgress;
  for (int i = 0; i < 100000 && Status == PathStatus::InProgress; ++i) {
    Status = Pathfinder::Step(State, G, kPlainsOnly, Budget);
  }
  REQUIRE(Status == PathStatus::Found);
  return Pathfinder::ReconstructPath(State);
}

float PathCost(const Globe& G, uint32_t Start,
               const std::deque<uint32_t>& Path) {
  float Cost = 0.f;
  uint32_t Prev = Start;
  for (uint32_t T : Path) {
    Cost += (G.GetTileSurfacePosition(T) - G.GetTileSurfacePosition(Prev))
                .Length();
    Prev = T;
  }
  return Cost;
}

// plain Dijkstra over the same edge costs Step() uses, for the optimum
float ShortestCost(const Globe& G, uint32_t Start, uint32_t Goal) {
  using Entry = std::pair<float, uint32_t>;
  std::vector<float> Dist(G.GetTileCount(), Pathfinder::kUnreached);
  std::priority_queue<Entry, std::vector<Entry>, std::greater<Entry>> Open;
  Dist[Start] = 0.f;
  Open.push({0.f, Start});
  while (!Open.empty()) {
    const auto [D, T] = Open.top();
    Open.pop();
    if (T == Goal) return D;
    if (D > Dist[T]) continue;
    const Tile& Tl = G.GetTile(T);
    for (uint8_t i = 0; i < Tl.GetNeighborCount(); ++i) {
      const uint32_t N = Tl.GetNeighbor(i);
      const float ND = D + (G.GetTileSurfacePosition(N) -
                            G.GetTileSurfacePosition(T)).Length();
      if (ND < Dist[N]) {
        Dist[N] = ND;
        Open.push({ND, N});
      }
    }
  }
  return Pathfinder::kUnreached;
}

bool AreNeighbors(const Globe& G, uint32_t A, uint32_t B) {
  const Tile& T = G.GetTile(A);
  for (uint8_t i = 0; i < T.GetNeighborCount(); ++i) {
    if (T.GetNeighbor(i) == B) return true;
  }
  return false;
}

}  // namespace

TEST_CASE("BiomeMask - allows exactly the biomes set in it") {
  const BiomeMask Mask = BiomeBit(BiomeType::Plains) |
                         BiomeBit(BiomeType::Desert);
  CHECK(MaskAllows(Mask, BiomeType::Plains));
  CHECK(MaskAllows(Mask, BiomeType::Desert));
  CHECK_FALSE(MaskAllows(Mask, BiomeType::Ocean));
  CHECK_FALSE(MaskAllows(0, BiomeType::Plains));
}

TEST_CASE("BiomeMask - a value outside the enum is never allowed") {
  CHECK_FALSE(MaskAllows(~BiomeMask{0}, BiomeType::Count));
  CHECK_FALSE(MaskAllows(~BiomeMask{0}, static_cast<BiomeType>(200)));
}

TEST_CASE("MovableComponent - ignores biome values outside the enum") {
  MovableComponent Mover({BiomeType::Forest, BiomeType::Count});
  CHECK(Mover.CanMoveOn(BiomeType::Forest));
  CHECK_FALSE(Mover.CanMoveOn(BiomeType::Count));
  CHECK(Mover.MovableBiomes == BiomeBit(BiomeType::Forest));
}

TEST_CASE("Pathfinder - ExpansionsPerSearch splits the tick budget") {
  CHECK(Pathfinder::ExpansionsPerSearch(0) == Pathfinder::kExpansionsPerTick);
  CHECK(Pathfinder::ExpansionsPerSearch(1) == Pathfinder::kExpansionsPerTick);
  CHECK(Pathfinder::ExpansionsPerSearch(4) ==
        Pathfinder::kExpansionsPerTick / 4);
  // never below the floor, however many searches are running
  CHECK(Pathfinder::ExpansionsPerSearch(1000000) ==
        Pathfinder::kMinExpansionsPerSearch);
}

TEST_CASE("Pathfinder - a start or goal beyond the globe fails, not crashes") {
  const Globe G = MakeUniformGlobe(2);
  AStarState State = Pathfinder::BeginSearch(G, G.GetTileCount(), 0);
  CHECK(Pathfinder::Step(State, G, kPlainsOnly, 64) == PathStatus::Failed);
  CHECK(Pathfinder::ReconstructPath(State).empty());

  State = Pathfinder::BeginSearch(G, 0, InvalidTileID);
  CHECK(Pathfinder::Step(State, G, kPlainsOnly, 64) == PathStatus::Failed);
}

TEST_CASE("Pathfinder - weighted search stays within its bound of the "
          "shortest path, and every step is a real passable move") {
  const Globe G = MakeUniformGlobe(6);
  const uint32_t Start = PoleTile(G, true);
  const uint32_t Goal = PoleTile(G, false);

  const std::deque<uint32_t> Path = Solve(G, Start, Goal, 4096);
  REQUIRE_FALSE(Path.empty());
  CHECK(Path.back() == Goal);

  uint32_t Prev = Start;
  for (uint32_t T : Path) {
    CHECK(AreNeighbors(G, Prev, T));
    CHECK(MaskAllows(kPlainsOnly, G.GetTile(T).GetBiome()));
    Prev = T;
  }

  const float Optimal = ShortestCost(G, Start, Goal);
  CHECK(PathCost(G, Start, Path) <=
        Optimal * Pathfinder::kHeuristicWeight + 1e-4f);
}

TEST_CASE("Pathfinder - the path is the same however the budget slices it") {
  const Globe G = MakeUniformGlobe(5);
  const uint32_t Start = PoleTile(G, true);
  const uint32_t Goal = PoleTile(G, false);

  const std::deque<uint32_t> Whole = Solve(G, Start, Goal, 100000);
  CHECK(Solve(G, Start, Goal, 1) == Whole);
  CHECK(Solve(G, Start, Goal, 7) == Whole);
  CHECK(Solve(G, Start, Goal, 100000) == Whole);
}

TEST_CASE("Pathfinder - LabelRegions puts a uniform globe in one region") {
  const Globe G = MakeUniformGlobe(3);
  const std::vector<uint32_t> Labels = Pathfinder::LabelRegions(G,
                                                                kPlainsOnly);
  REQUIRE(Labels.size() == G.GetTileCount());
  for (uint32_t Label : Labels) {
    CHECK_EQ(Label, 0);
  }
}

TEST_CASE("Pathfinder - LabelRegions leaves impassable tiles unlabelled") {
  const Globe G = MakeUniformGlobe(3);
  const std::vector<uint32_t> Labels = Pathfinder::LabelRegions(G, 0);
  for (uint32_t Label : Labels) {
    CHECK(Label == Pathfinder::kNoRegion);
  }
}

TEST_CASE("Pathfinder - LabelRegions separates continents split by ocean") {
  const Globe G = MakeTwoContinentGlobe();
  const std::vector<uint32_t> Labels = Pathfinder::LabelRegions(G,
                                                                kPlainsOnly);
  const uint32_t North = Labels[PoleTile(G, true)];
  const uint32_t South = Labels[PoleTile(G, false)];
  CHECK(North != Pathfinder::kNoRegion);
  CHECK(South != Pathfinder::kNoRegion);
  CHECK(North != South);

  // a mover that can swim sees one world
  const std::vector<uint32_t> Swimmer = Pathfinder::LabelRegions(
      G, kPlainsOnly | BiomeBit(BiomeType::Ocean));
  CHECK_EQ(Swimmer[PoleTile(G, true)], Swimmer[PoleTile(G, false)]);
}

TEST_CASE("Pathfinder - MayConnect rules out only what can't be reached") {
  const Globe G = MakeTwoContinentGlobe();
  const std::vector<uint32_t> Labels = Pathfinder::LabelRegions(G,
                                                                kPlainsOnly);
  const uint32_t North = PoleTile(G, true);
  const uint32_t South = PoleTile(G, false);
  const uint32_t NorthNeighbor = G.GetTile(North).GetNeighbor(0);

  uint32_t Sea = InvalidTileID;
  for (uint32_t i = 0; i < G.GetTileCount() && Sea == InvalidTileID; ++i) {
    if (G.GetTile(i).GetBiome() == BiomeType::Ocean) Sea = i;
  }
  REQUIRE(Sea != InvalidTileID);

  CHECK_FALSE(Pathfinder::MayConnect(Labels, North, South));
  CHECK(Pathfinder::MayConnect(Labels, North, NorthNeighbor));
  CHECK_FALSE(Pathfinder::MayConnect(Labels, North, Sea));
  // standing still is always fine, and a stranded unit may still walk off
  CHECK(Pathfinder::MayConnect(Labels, Sea, Sea));
  CHECK(Pathfinder::MayConnect(Labels, Sea, North));
  // out of range is left for Step() to fail
  CHECK(Pathfinder::MayConnect(Labels, InvalidTileID, North));
}

TEST_CASE("Pathfinder - MayConnect agrees with a full search") {
  const Globe G = MakeTwoContinentGlobe();
  const std::vector<uint32_t> Labels = Pathfinder::LabelRegions(G,
                                                                kPlainsOnly);
  const uint32_t North = PoleTile(G, true);
  const uint32_t South = PoleTile(G, false);

  AStarState State = Pathfinder::BeginSearch(G, North, South);
  PathStatus Status = PathStatus::InProgress;
  while (Status == PathStatus::InProgress) {
    Status = Pathfinder::Step(State, G, kPlainsOnly, 4096);
  }
  CHECK(Status == PathStatus::Failed);
  CHECK_FALSE(Pathfinder::MayConnect(Labels, North, South));
}

TEST_CASE("Pathfinder - RegionCache builds each mask once until cleared") {
  const Globe G = MakeTwoContinentGlobe();
  Pathfinder::RegionCache Cache;

  const std::vector<uint32_t>* First = &Cache.Get(G, kPlainsOnly);
  CHECK(&Cache.Get(G, kPlainsOnly) == First);
  CHECK(*First == Pathfinder::LabelRegions(G, kPlainsOnly));

  const BiomeMask Swim = kPlainsOnly | BiomeBit(BiomeType::Ocean);
  CHECK(Cache.Get(G, Swim) == Pathfinder::LabelRegions(G, Swim));

  Cache.Clear();
  CHECK(Cache.Get(G, kPlainsOnly) == Pathfinder::LabelRegions(G, kPlainsOnly));
}
