// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <deque>
#include <vector>

#include "DetachedRenderQueue.h"
#include "TestGlobe.h"
#include "sim/Globe.h"
#include "sim/Pathfinder.h"
#include "sim/TransformComponent.h"
#include "sim/TraversalComponents.h"
#include "sim/WorldManager.h"

// a search runs from the goal back to every start that wants a route there,
// so a group order is one search however many units are in the group. these
// cover sharing a search, and the tick's expansion budget holding however
// many searches there are

namespace {
const BiomeMask kPlainsOnly = BiomeBit(BiomeType::Plains);

Globe UniformGlobe(unsigned int Freq) {
  Globe G;
  G.Generate(Freq, 1);
  for (uint32_t i = 0; i < G.GetTileCount(); ++i) {
    G.GetTile(i).SetBiome(BiomeType::Plains);
  }
  return G;
}

PathStatus Finish(AStarState& State, const Globe& G, BiomeMask Movable) {
  PathStatus Status = PathStatus::InProgress;
  for (int i = 0; i < 100000 && Status == PathStatus::InProgress; ++i) {
    Status = Pathfinder::Step(State, G, Movable, 64);
  }
  return Status;
}

bool AreNeighbors(const Globe& G, uint32_t A, uint32_t B) {
  const Tile& T = G.GetTile(A);
  for (uint8_t i = 0; i < T.GetNeighborCount(); ++i) {
    if (T.GetNeighbor(i) == B) return true;
  }
  return false;
}

// a route a unit can walk: each step to a neighbour, onto walkable ground,
// ending on the goal
void CheckWalkable(const Globe& G, uint32_t From, uint32_t Goal,
                   const std::deque<uint32_t>& Path, BiomeMask Movable) {
  REQUIRE_FALSE(Path.empty());
  CHECK_EQ(Path.back(), Goal);
  uint32_t Prev = From;
  for (uint32_t T : Path) {
    CHECK(AreNeighbors(G, Prev, T));
    CHECK(MaskAllows(Movable, G.GetTile(T).GetBiome()));
    Prev = T;
  }
}

const std::vector<BiomeType> kEveryBiome = {
    BiomeType::Ocean,  BiomeType::Plains, BiomeType::Forest,
    BiomeType::Desert, BiomeType::Tundra, BiomeType::Mountain,
    BiomeType::Ice};  // NOLINT(whitespace/indent_namespace)

entt::entity PlaceWalker(WorldManager* WM, const Globe& G, uint32_t Tile) {
  return WM->CompFactory->SpawnUnit(SpawnUnitCommand(
      "walker", "unit.gltf", "walker_ent", G.GetTileSurfacePosition(Tile),
      G.GetTileSurfaceNormal(Tile), kEveryBiome, 100.f, 0.1f, 5.f, 1, 1.f));
}

void Order(WorldManager* WM, const Globe& G, entt::entity Unit,
           uint32_t Goal) {
  WM->CompFactory->CommandQueue->Enqueue(MoveUnitCommand(
      Unit, G.GetTileSurfacePosition(Goal), G.GetTileSurfaceNormal(Goal),
      G.GetTile(Goal).GetBiome(), 1));
}

size_t Waiting(const WorldManager& WM) {
  return WM.GetRegistry().view<PathRequestComponent>().size();
}
}  // namespace

TEST_CASE("Pathfinder - one search gives a route from every start it is "
          "asked for") {
  const Globe G = UniformGlobe(4);
  const uint32_t Goal = 0;
  const std::vector<uint32_t> Starts = {G.GetTileCount() - 1,
                                        G.GetTileCount() / 2, 7, 19};
  AStarState State = Pathfinder::BeginSearch(G, Starts[0], Goal);
  for (uint32_t Start : Starts) {
    Pathfinder::Want(State, G, kPlainsOnly, Start);
  }
  REQUIRE(Finish(State, G, kPlainsOnly) == PathStatus::Found);

  for (uint32_t Start : Starts) {
    REQUIRE(Pathfinder::Reached(State, Start));
    CheckWalkable(G, Start, Goal,
                  Pathfinder::ReconstructPath(State, Start), kPlainsOnly);
  }
  CHECK(Pathfinder::ReconstructPath(State) ==
        Pathfinder::ReconstructPath(State, Starts[0]));
}

TEST_CASE("Pathfinder - a start the search has already reached needs no "
          "more work") {
  const Globe G = UniformGlobe(4);
  const uint32_t Start = G.GetTileCount() - 1;
  AStarState State = Pathfinder::BeginSearch(G, Start, 0);
  REQUIRE(Finish(State, G, kPlainsOnly) == PathStatus::Found);

  // every tile the route passes through has been reached on the way
  const std::deque<uint32_t> Path = Pathfinder::ReconstructPath(State);
  REQUIRE(Path.size() >= 2);
  Pathfinder::Want(State, G, kPlainsOnly, Path.front());
  CHECK(State.Waiting.empty());
  CHECK_EQ(Pathfinder::Step(State, G, kPlainsOnly, 0), PathStatus::Found);
}

TEST_CASE("Pathfinder - wanting a tile off the globe, or from an unset "
          "search, changes nothing") {
  const Globe G = UniformGlobe(2);
  AStarState State = Pathfinder::BeginSearch(G, 1, 0);
  Pathfinder::Want(State, G, kPlainsOnly, G.GetTileCount());
  Pathfinder::Want(State, G, kPlainsOnly, InvalidTileID);
  CHECK_EQ(State.Waiting.size(), 1);

  AStarState Unset = Pathfinder::BeginSearch(G, G.GetTileCount(), 0);
  Pathfinder::Want(Unset, G, kPlainsOnly, 1);
  CHECK(Unset.Waiting.empty());
  CHECK_EQ(Pathfinder::Step(Unset, G, kPlainsOnly, 64), PathStatus::Failed);
}

TEST_CASE("Pathfinder - a unit standing on ground it can't walk steps off "
          "it, whether it asked first or after the search went past") {
  Globe G = UniformGlobe(4);
  const uint32_t Goal = 0;
  const uint32_t Stranded = G.GetTileCount() / 2;
  G.GetTile(Stranded).SetBiome(BiomeType::Ocean);

  SUBCASE("asked from the start") {
    AStarState State = Pathfinder::BeginSearch(G, Stranded, Goal);
    REQUIRE(Finish(State, G, kPlainsOnly) == PathStatus::Found);
    CheckWalkable(G, Stranded, Goal, Pathfinder::ReconstructPath(State),
                  kPlainsOnly);
  }
  SUBCASE("asked once the search had already passed it") {
    AStarState State =
        Pathfinder::BeginSearch(G, G.GetTileCount() - 1, Goal);
    // run until every walkable tile is finished with, so the stranded tile's
    // neighbours are all closed before it is asked about
    for (uint32_t T = 1; T < G.GetTileCount(); ++T) {
      if (T != Stranded) {
        Pathfinder::Want(State, G, kPlainsOnly, T);
      }
    }
    REQUIRE(Finish(State, G, kPlainsOnly) == PathStatus::Found);
    REQUIRE_FALSE(Pathfinder::Reached(State, Stranded));

    Pathfinder::Want(State, G, kPlainsOnly, Stranded);
    CHECK(Pathfinder::Reached(State, Stranded));
    CheckWalkable(G, Stranded, Goal,
                  Pathfinder::ReconstructPath(State, Stranded), kPlainsOnly);
  }
}

TEST_CASE("Pathfinder - a start that can't be reached fails the search, and "
          "the starts that could still have their routes") {
  Globe G = UniformGlobe(4);
  const uint32_t Goal = 0;
  const uint32_t Reachable = G.GetTileCount() - 1;
  // an island: a tile whose every neighbour is ocean
  const uint32_t Island = G.GetTileCount() / 2;
  const Tile& IslandTile = G.GetTile(Island);
  for (uint8_t i = 0; i < IslandTile.GetNeighborCount(); ++i) {
    const uint32_t Shore = IslandTile.GetNeighbor(i);
    REQUIRE((Shore != Goal && Shore != Reachable));
    G.GetTile(Shore).SetBiome(BiomeType::Ocean);
  }

  AStarState State = Pathfinder::BeginSearch(G, Reachable, Goal);
  Pathfinder::Want(State, G, kPlainsOnly, Island);
  CHECK_EQ(Finish(State, G, kPlainsOnly), PathStatus::Failed);
  CHECK_FALSE(Pathfinder::Reached(State, Island));
  CHECK(Pathfinder::ReconstructPath(State, Island).empty());
  REQUIRE(Pathfinder::Reached(State, Reachable));
  CheckWalkable(G, Reachable, Goal, Pathfinder::ReconstructPath(State),
                kPlainsOnly);
}

TEST_CASE("Pathfinder - the searches stepped in a tick never spend more than "
          "the tick's budget, and at least one is always stepped") {
  CHECK_EQ(Pathfinder::SearchesPerTick(0), 0);
  for (size_t Searches : {1u, 2u, 3u, 63u, 64u, 65u, 100u, 4096u, 100000u}) {
    const size_t Stepped = Pathfinder::SearchesPerTick(Searches);
    CHECK_GE(Stepped, 1);
    CHECK(Stepped <= Searches);
    CHECK(Stepped * Pathfinder::ExpansionsPerSearch(Searches) <=
          static_cast<size_t>(Pathfinder::kExpansionsPerTick));
  }
  // up to the floor, every search is stepped every tick
  CHECK_EQ(Pathfinder::SearchesPerTick(64), 64);
  CHECK_EQ(Pathfinder::SearchesPerTick(100), 64);
}

TEST_CASE("Group order - every unit sent to one tile gets its route") {
  DetachedRenderQueue NoRenderer;
  SimulationLinks Links = NoRenderer.Links();
  Links.World = &TestGlobe();
  WorldManager WM(Links);
  const Globe& G = TestGlobe();

  std::vector<entt::entity> Units;
  for (uint32_t T = 0; T < 40; ++T) {
    Units.push_back(PlaceWalker(&WM, G, T));
  }
  const uint32_t Goal = G.GetTileCount() - 1;
  for (const entt::entity Unit : Units) {
    Order(&WM, G, Unit, Goal);
  }
  int Ticks = 0;
  do {
    WM.Step();
    ++Ticks;
  } while (Waiting(WM) > 0 && Ticks < 1000);

  REQUIRE(Waiting(WM) == 0);
  for (const entt::entity Unit : Units) {
    const MovableComponent* Mover =
        WM.CompFactory->TryGetComponent<MovableComponent>(Unit);
    REQUIRE(Mover != nullptr);
    // a unit already on the goal has nowhere to go
    const Vec3 At =
        WM.CompFactory->TryGetComponent<TransformComponent>(Unit)->Position;
    if (G.FindTileAt(At - G.GetCenter()) != Goal) {
      CHECK_FALSE(Mover->Path.empty());
    }
  }
}

TEST_CASE("Group order - more searches than one tick can step all finish, "
          "taking turns") {
  DetachedRenderQueue NoRenderer;
  SimulationLinks Links = NoRenderer.Links();
  Links.World = &TestGlobe();
  WorldManager WM(Links);
  const Globe& G = TestGlobe();

  // every unit to a goal of its own: one search each, more than the floor
  // lets one tick step
  const uint32_t Count = 70;
  REQUIRE(G.GetTileCount() >= Count);
  REQUIRE(Pathfinder::SearchesPerTick(Count) < Count);
  std::vector<entt::entity> Units;
  for (uint32_t T = 0; T < Count; ++T) {
    Units.push_back(PlaceWalker(&WM, G, T));
  }
  for (uint32_t i = 0; i < Count; ++i) {
    Order(&WM, G, Units[i], G.GetTileCount() - 1 - i);
  }
  int Ticks = 0;
  do {
    WM.Step();
    ++Ticks;
  } while (Waiting(WM) > 0 && Ticks < 1000);

  CHECK_EQ(Waiting(WM), 0);
  // each has a route, or has walked it already
  for (uint32_t i = 0; i < Count; ++i) {
    const MovableComponent* Mover =
        WM.CompFactory->TryGetComponent<MovableComponent>(Units[i]);
    const Vec3 At =
        WM.CompFactory->TryGetComponent<TransformComponent>(Units[i])
            ->Position;
    CHECK((!Mover->Path.empty() ||
           G.FindTileAt(At - G.GetCenter()) == G.GetTileCount() - 1 - i));
  }
}
