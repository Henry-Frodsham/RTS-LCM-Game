// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <vector>

#include "DetachedRenderQueue.h"
#include "sim/Globe.h"
#include "core/SimMath.h"
#include "TestGlobe.h"
#include "sim/TransformComponent.h"
#include "sim/TraversalComponents.h"
#include "sim/UnitRenderEvent.h"
#include "sim/WorldManager.h"

// the simulation reaches its globe only through SimulationLinks::World, or a
// GlobeBuiltEvent on its link inbox. these check both sides of that: with no
// globe the move and preview paths do nothing rather than dereference null,
// and with one a unit walks the globe's own tiles and ends up exactly where
// the globe says the tile is

namespace {
const std::vector<BiomeType> kEveryBiome = {
    BiomeType::Ocean,  BiomeType::Plains, BiomeType::Forest,
    BiomeType::Desert, BiomeType::Tundra, BiomeType::Mountain,
    BiomeType::Ice};  // NOLINT(whitespace/indent_namespace)

// a tile two steps from Start, so a walk to it passes through another tile
uint32_t TileTwoStepsFrom(const Globe& G, uint32_t Start) {
  const Tile& First = G.GetTile(G.GetTile(Start).GetNeighbor(0));
  for (uint8_t i = 0; i < First.GetNeighborCount(); ++i) {
    const uint32_t Candidate = First.GetNeighbor(i);
    if (Candidate == Start) {
      continue;
    }
    bool NextToStart = false;
    const Tile& StartTile = G.GetTile(Start);
    for (uint8_t j = 0; j < StartTile.GetNeighborCount(); ++j) {
      NextToStart |= StartTile.GetNeighbor(j) == Candidate;
    }
    if (!NextToStart) {
      return Candidate;
    }
  }
  return InvalidTileID;
}

// a unit allowed on every biome, so no route is ever refused for terrain,
// standing on Start
entt::entity PlaceWalker(WorldManager* WM, int OwnerID,
                         const Globe& G, uint32_t Start) {
  const entt::entity Entity = WM->CompFactory->SpawnUnit(SpawnUnitCommand(
      "walker", "unit.gltf", "walker_ent",
      G.GetTileSurfacePosition(Start), G.GetTileSurfaceNormal(Start),
      kEveryBiome, 100.f, 0.1f, 5.f, OwnerID, 1.f));
  WM->Step();
  return Entity;
}

void RunTicks(WorldManager* WM, int Ticks) {
  for (int i = 0; i < Ticks; ++i) {
    WM->Step();
  }
}
}  // namespace

// ------------------------------------------------------------- no globe

TEST_CASE("Simulation with no globe - a move order starts no path search and "
         "the unit stays where it is") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  const Globe& G = TestGlobe();

  const entt::entity Unit = PlaceWalker(&WM, 1, G, 0);
  const Vec3 Start =
      WM.CompFactory->TryGetComponent<TransformComponent>(Unit)->Position;

  const uint32_t Goal = TileTwoStepsFrom(G, 0);
  WM.CompFactory->CommandQueue->Enqueue(MoveUnitCommand(
      Unit, G.GetTileSurfacePosition(Goal), G.GetTileSurfaceNormal(Goal),
      G.GetTile(Goal).GetBiome(), 1));
  RunTicks(&WM, 5);

  CHECK(WM.CompFactory->TryGetComponent<PathRequestComponent>(Unit) ==
        nullptr);
  CHECK(WM.CompFactory->TryGetComponent<TransformComponent>(Unit)->Position ==
        Start);
}

TEST_CASE("Simulation with no globe - a path preview starts no search") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  const Globe& G = TestGlobe();

  const entt::entity Unit = PlaceWalker(&WM, 1, G, 0);
  const uint32_t Goal = TileTwoStepsFrom(G, 0);
  WM.CompFactory->CommandQueue->Enqueue(PreviewPathCommand(
      Unit, G.GetTileSurfacePosition(Goal), G.GetTile(Goal).GetBiome(),
      1));
  RunTicks(&WM, 1);

  CHECK(WM.CompFactory->TryGetComponent<PathPreviewRequestComponent>(Unit) ==
        nullptr);
}

TEST_CASE("Simulation with no globe - a unit already holding a path does not "
         "move along it") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  const Globe& G = TestGlobe();

  const entt::entity Unit = PlaceWalker(&WM, 1, G, 0);
  const Vec3 Start =
      WM.CompFactory->TryGetComponent<TransformComponent>(Unit)->Position;

  // a path can't be made without a globe, but nothing stops one being handed
  // over directly, and walking it would need the globe to say where its
  // tiles are
  WM.CompFactory->TryGetComponent<MovableComponent>(Unit)->Path = {
      G.GetTile(0).GetNeighbor(0)};
  RunTicks(&WM, 5);

  CHECK(WM.CompFactory->TryGetComponent<TransformComponent>(Unit)->Position ==
        Start);
  CHECK(WM.CompFactory->TryGetComponent<MovableComponent>(Unit)->Path.size() ==
        1);
}

// ------------------------------------------------------------ with a globe

TEST_CASE("Simulation with a globe - a unit crosses ice at a quarter of its "
          "speed") {
  // how far one tick takes a slow walker towards tile 0's first neighbour,
  // with that neighbour made Biome
  const auto OneTickTowards = [](BiomeType Biome) {
    Globe G = TestGlobe();
    const uint32_t Next = G.GetTile(0).GetNeighbor(0);
    G.GetTile(Next).SetBiome(Biome);
    DetachedRenderQueue NoRenderer;
    SimulationLinks Links = NoRenderer.Links();
    Links.World = &G;
    WorldManager WM(Links);

    const entt::entity Unit = PlaceWalker(&WM, 1, G, 0);
    MovableComponent* Mover =
        WM.CompFactory->TryGetComponent<MovableComponent>(Unit);
    Mover->Speed = 1e-3f;  // well short of the tile in one tick
    Mover->Path = {Next};
    WM.Step();
    return (WM.CompFactory->TryGetComponent<TransformComponent>(Unit)
                ->Position -
            G.GetTileSurfacePosition(0))
        .Length();
  };
  const float OnPlains = OneTickTowards(BiomeType::Plains);
  const float OnIce = OneTickTowards(BiomeType::Ice);
  REQUIRE_GT(OnIce, 0.f);
  CHECK_EQ(OnPlains / OnIce,
           doctest::Approx(BiomeTravelCost(BiomeType::Ice)).epsilon(0.01));
}

TEST_CASE("Simulation with a globe - a move order walks the unit to the goal "
         "tile's surface, standing on its normal") {
  DetachedRenderQueue NoRenderer;
  SimulationLinks Links = NoRenderer.Links();
  Links.World = &TestGlobe();
  WorldManager WM(Links);
  const Globe& G = TestGlobe();

  const entt::entity Unit = PlaceWalker(&WM, 1, G, 0);
  const uint32_t Goal = TileTwoStepsFrom(G, 0);
  REQUIRE(Goal != InvalidTileID);

  WM.CompFactory->CommandQueue->Enqueue(MoveUnitCommand(
      Unit, G.GetTileSurfacePosition(Goal), G.GetTileSurfaceNormal(Goal),
      G.GetTile(Goal).GetBiome(), 1));
  RunTicks(&WM, 100);

  const TransformComponent* Transform =
      WM.CompFactory->TryGetComponent<TransformComponent>(Unit);
  const MovableComponent* Mover =
      WM.CompFactory->TryGetComponent<MovableComponent>(Unit);
  CHECK(WM.CompFactory->TryGetComponent<PathRequestComponent>(Unit) ==
        nullptr);
  CHECK(Mover->Path.empty());
  // arrival assigns the tile's position and normal outright, so these are
  // exact. they are in the globe's own frame (Center included once)
  CHECK(Transform->Position == G.GetTileSurfacePosition(Goal));
  CHECK(Transform->Up == G.GetTileSurfaceNormal(Goal));
}

TEST_CASE("Simulation with a globe - a move or preview from a player who "
         "doesn't own the unit is ignored") {
  DetachedRenderQueue NoRenderer;
  SimulationLinks Links = NoRenderer.Links();
  Links.World = &TestGlobe();
  WorldManager WM(Links);
  const Globe& G = TestGlobe();

  const entt::entity Unit = PlaceWalker(&WM, 1, G, 0);
  const Vec3 Start =
      WM.CompFactory->TryGetComponent<TransformComponent>(Unit)->Position;
  const uint32_t Goal = TileTwoStepsFrom(G, 0);
  REQUIRE(Goal != InvalidTileID);

  WM.CompFactory->CommandQueue->Enqueue(MoveUnitCommand(
      Unit, G.GetTileSurfacePosition(Goal), G.GetTileSurfaceNormal(Goal),
      G.GetTile(Goal).GetBiome(), 2));
  WM.CompFactory->CommandQueue->Enqueue(PreviewPathCommand(
      Unit, G.GetTileSurfacePosition(Goal), G.GetTile(Goal).GetBiome(), 2));
  RunTicks(&WM, 100);

  CHECK(WM.CompFactory->TryGetComponent<PathRequestComponent>(Unit) ==
        nullptr);
  CHECK(WM.CompFactory->TryGetComponent<PathPreviewRequestComponent>(Unit) ==
        nullptr);
  CHECK(WM.CompFactory->TryGetComponent<MovableComponent>(Unit)
            ->PreviewPath.empty());
  CHECK(WM.CompFactory->TryGetComponent<TransformComponent>(Unit)->Position ==
        Start);
}

TEST_CASE("Simulation with a globe - a path preview sends the route from the "
         "unit to the goal tile and leaves the unit where it is") {
  DetachedRenderQueue NoRenderer;
  SimulationLinks Links = NoRenderer.Links();
  Links.World = &TestGlobe();
  WorldManager WM(Links);
  const Globe& G = TestGlobe();

  std::vector<UpdatePathPreviewEvent> Sent;
  NoRenderer.Bus.Subscribe<UpdatePathPreviewEvent>(
      [&Sent](const UpdatePathPreviewEvent& Event) { Sent.push_back(Event); });

  const entt::entity Unit = PlaceWalker(&WM, 3, G, 0);
  const Vec3 Start =
      WM.CompFactory->TryGetComponent<TransformComponent>(Unit)->Position;
  const uint32_t Goal = TileTwoStepsFrom(G, 0);
  REQUIRE(Goal != InvalidTileID);

  WM.CompFactory->CommandQueue->Enqueue(PreviewPathCommand(
      Unit, G.GetTileSurfacePosition(Goal), G.GetTile(Goal).GetBiome(),
      3));
  RunTicks(&WM, 10);
  NoRenderer.Queue.Dispatch();

  REQUIRE_FALSE(Sent.empty());
  const UpdatePathPreviewEvent& Last = Sent.back();
  CHECK(Last.Visible);
  CHECK_EQ(Last.OwnerID, 3);
  REQUIRE(Last.Points.size() >= 3);  // the unit, a tile between, the goal
  CHECK(Last.Points.front() == Start);
  CHECK(Last.Points.back() == G.GetTileSurfacePosition(Goal));
  CHECK(WM.CompFactory->TryGetComponent<TransformComponent>(Unit)->Position ==
        Start);
}

TEST_CASE("Simulation with a globe - a cancelled preview draws nothing, even "
         "when its search had been asked for in the same tick") {
  DetachedRenderQueue NoRenderer;
  SimulationLinks Links = NoRenderer.Links();
  Links.World = &TestGlobe();
  WorldManager WM(Links);
  const Globe& G = TestGlobe();

  std::vector<UpdatePathPreviewEvent> Sent;
  NoRenderer.Bus.Subscribe<UpdatePathPreviewEvent>(
      [&Sent](const UpdatePathPreviewEvent& Event) { Sent.push_back(Event); });

  const entt::entity Unit = PlaceWalker(&WM, 3, G, 0);
  const uint32_t Goal = TileTwoStepsFrom(G, 0);
  REQUIRE(Goal != InvalidTileID);

  WM.CompFactory->CommandQueue->Enqueue(PreviewPathCommand(
      Unit, G.GetTileSurfacePosition(Goal), G.GetTile(Goal).GetBiome(),
      3));
  WM.CompFactory->CommandQueue->Enqueue(CancelPathPreviewCommand(3));
  RunTicks(&WM, 10);
  NoRenderer.Queue.Dispatch();

  CHECK(WM.CompFactory->TryGetComponent<PathPreviewRequestComponent>(Unit) ==
        nullptr);
  REQUIRE_FALSE(Sent.empty());
  for (const UpdatePathPreviewEvent& Event : Sent) {
    CHECK_FALSE(Event.Visible);
    CHECK_EQ(Event.OwnerID, 3);
  }
}
