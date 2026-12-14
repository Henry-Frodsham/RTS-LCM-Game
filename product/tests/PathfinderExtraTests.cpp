// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <deque>
#include <unordered_set>
#include <utility>
#include <vector>

#include "sim/Globe.h"
#include "sim/Pathfinder.h"

namespace {

// BFS out to an exact hop distance - guarantees a tile that's genuinely N
// hops away rather than one that might loop back onto Start by chance
uint32_t FindTileAtHopDistance(const Globe& G, uint32_t Start, int Hops) {
  std::vector<uint32_t> Frontier{Start};
  std::unordered_set<uint32_t> Visited{Start};
  for (int h = 0; h < Hops && !Frontier.empty(); ++h) {
    std::vector<uint32_t> NextFrontier;
    for (uint32_t T : Frontier) {
      const Tile& Tl = G.GetTile(T);
      for (uint8_t i = 0; i < Tl.GetNeighborCount(); ++i) {
        const uint32_t N = Tl.GetNeighbor(i);
        if (Visited.insert(N).second) {
          NextFrontier.push_back(N);
        }
      }
    }
    Frontier = std::move(NextFrontier);
  }
  return Frontier.empty() ? Start : Frontier.front();
}

Globe MakeUniformGlobe(unsigned int Freq = 2) {
  Globe G;
  G.Generate(Freq, 1);
  for (uint32_t i = 0; i < G.GetTileCount(); ++i) {
    G.GetTile(i).SetBiome(BiomeType::Plains);
  }
  return G;
}

BiomeMask AllowOnly(std::initializer_list<BiomeType> Allowed) {
  BiomeMask Mask = 0;
  for (BiomeType B : Allowed) {
    Mask |= BiomeBit(B);
  }
  return Mask;
}

PathStatus RunToCompletion(AStarState& State, const Globe& G,
                           BiomeMask Movable,
                           int BudgetPerStep, int MaxSteps = 10000) {
  PathStatus Status = PathStatus::InProgress;
  for (int i = 0; i < MaxSteps && Status == PathStatus::InProgress; ++i) {
    Status = Pathfinder::Step(State, G, Movable, BudgetPerStep);
  }
  return Status;
}

}  // namespace

TEST_CASE("Pathfinder - a route goes round ice when it can, and over it when "
          "it can't") {
  Globe G = MakeUniformGlobe(8);
  const uint32_t Start = 0;
  const uint32_t Goal = FindTileAtHopDistance(G, Start, 4);
  const BiomeMask Walker = AllowOnly({BiomeType::Plains, BiomeType::Ice});

  AStarState Clear = Pathfinder::BeginSearch(G, Start, Goal);
  REQUIRE(RunToCompletion(Clear, G, Walker, 64) == PathStatus::Found);
  const std::deque<uint32_t> Direct = Pathfinder::ReconstructPath(Clear);

  SUBCASE("ice on the direct route is skirted") {
    for (size_t i = 0; i + 1 < Direct.size(); ++i) {
      G.GetTile(Direct[i]).SetBiome(BiomeType::Ice);
    }
    AStarState Search = Pathfinder::BeginSearch(G, Start, Goal);
    REQUIRE(RunToCompletion(Search, G, Walker, 64) == PathStatus::Found);
    for (uint32_t T : Pathfinder::ReconstructPath(Search)) {
      CHECK(G.GetTile(T).GetBiome() != BiomeType::Ice);
    }
  }

  SUBCASE("ice everywhere is still crossed, by the same route") {
    for (uint32_t i = 0; i < G.GetTileCount(); ++i) {
      G.GetTile(i).SetBiome(BiomeType::Ice);
    }
    AStarState Search = Pathfinder::BeginSearch(G, Start, Goal);
    REQUIRE(RunToCompletion(Search, G, Walker, 64) == PathStatus::Found);
    CHECK_EQ(Pathfinder::ReconstructPath(Search).size(), Direct.size());
  }

  SUBCASE("a mover that may not go on ice can't cross it at all") {
    for (uint32_t i = 0; i < G.GetTileCount(); ++i) {
      if (i != Start && i != Goal) G.GetTile(i).SetBiome(BiomeType::Ice);
    }
    AStarState Search = Pathfinder::BeginSearch(G, Start, Goal);
    CHECK(RunToCompletion(Search, G, AllowOnly({BiomeType::Plains}), 64) ==
          PathStatus::Failed);
  }
}

TEST_CASE("Pathfinder - on a generated globe a walker reaches the pole and a "
          "boat can't") {
  Globe G;
  G.Generate(20, 4321);
  const uint32_t Pole = G.FindTileAt(Vec3::UnitY());
  REQUIRE(G.GetTile(Pole).GetBiome() == BiomeType::Ice);

  const std::vector<uint32_t> Boat =
      Pathfinder::LabelRegions(G, AllowOnly({BiomeType::Ocean}));
  const std::vector<uint32_t> Walker = Pathfinder::LabelRegions(
      G, AllowOnly({BiomeType::Plains, BiomeType::Forest, BiomeType::Desert,
                    BiomeType::Tundra, BiomeType::Ice}));
  CHECK_EQ(Boat[Pole], Pathfinder::kNoRegion);
  CHECK_NE(Walker[Pole], Pathfinder::kNoRegion);
}

TEST_CASE("Pathfinder - BeginSearch seeds the open set with the goal tile, "
          "and touches no other") {
  // the search runs from the goal back to its starts
  Globe G = MakeUniformGlobe();
  const uint32_t Goal = G.GetTile(0).GetNeighbor(0);
  AStarState State = Pathfinder::BeginSearch(G, 0, Goal);
  CHECK_EQ(State.Start, 0);
  CHECK_EQ(State.OpenSet.size(), 1);
  CHECK_EQ(State.OpenSet.top().TileID, Goal);
  CHECK_EQ(State.Tiles.size(), 1);
  CHECK_EQ(State.Tiles.at(Goal).GScore, 0.f);
  CHECK_EQ(State.Waiting.count(0), 1);
}

TEST_CASE("Pathfinder - a search where Start equals Goal succeeds "
         "immediately with an empty path") {
  Globe G = MakeUniformGlobe();
  AStarState State = Pathfinder::BeginSearch(G, 3, 3);
  const auto Movable = AllowOnly({BiomeType::Plains});
  const PathStatus Status = Pathfinder::Step(State, G, Movable, 64);

  CHECK(Status == PathStatus::Found);
  CHECK(Pathfinder::ReconstructPath(State).empty());
}

TEST_CASE("Pathfinder - reconstructed single-hop path lands on a real "
         "neighbor of Start") {
  Globe G = MakeUniformGlobe();
  const uint32_t Start = 0;
  const uint32_t Goal = G.GetTile(Start).GetNeighbor(0);

  AStarState State = Pathfinder::BeginSearch(G, Start, Goal);
  const auto Movable = AllowOnly({BiomeType::Plains});
  RunToCompletion(State, G, Movable, 64);

  const std::deque<uint32_t> Path = Pathfinder::ReconstructPath(State);
  REQUIRE(Path.size() == 1);
  CHECK(Path.front() == Goal);
}

TEST_CASE("Pathfinder - fails immediately when no biome is movable") {
  Globe G = MakeUniformGlobe();
  const uint32_t Start = 0;
  const uint32_t Goal = G.GetTile(Start).GetNeighbor(0);

  AStarState State = Pathfinder::BeginSearch(G, Start, Goal);
  const BiomeMask NothingMovable = AllowOnly({});
  const PathStatus Status = Pathfinder::Step(State, G, NothingMovable, 64);

  CHECK(Status == PathStatus::Failed);
}

TEST_CASE("Pathfinder - a wide per-step budget finds the same destination "
         "as a tight one") {
  Globe G = MakeUniformGlobe(3);
  const uint32_t Start = 0;
  const uint32_t Goal = FindTileAtHopDistance(G, Start, 3);
  REQUIRE(Goal != Start);
  const auto Movable = AllowOnly({BiomeType::Plains});

  AStarState TightState = Pathfinder::BeginSearch(G, Start, Goal);
  const PathStatus TightStatus = RunToCompletion(TightState, G, Movable, 1);

  AStarState WideState = Pathfinder::BeginSearch(G, Start, Goal);
  const PathStatus WideStatus = RunToCompletion(WideState, G, Movable, 1000);

  CHECK(TightStatus == PathStatus::Found);
  CHECK(WideStatus == PathStatus::Found);
  CHECK(Pathfinder::ReconstructPath(TightState).back() == Goal);
  CHECK(Pathfinder::ReconstructPath(WideState).back() == Goal);
}
