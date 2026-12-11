// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <bit>
#include <cstdint>
#include <vector>

#include "DetachedRenderQueue.h"
#include "TestGlobe.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/UnitComponents.h"
#include "sim/WorldManager.h"

// a lockstep match only works if every machine computes the same game. these
// pin a globe and a battle to hashes taken on Windows (MSVC): the Linux build
// (GCC) must give the same bits, so a compiler, platform or setting that
// rounds one float differently fails here rather than in a match

namespace {
class Fnv1a {
 public:
  void Add(uint64_t Value) {
    for (int Byte = 0; Byte < 8; ++Byte) {
      Hash = (Hash ^ ((Value >> (Byte * 8)) & 0xff)) * 0x100000001b3ull;
    }
  }
  void Add(const Vec3& V) {
    Add(std::bit_cast<uint32_t>(V.x));
    Add(std::bit_cast<uint32_t>(V.y));
    Add(std::bit_cast<uint32_t>(V.z));
  }
  uint64_t Value() const { return Hash; }

 private:
  uint64_t Hash = 0xcbf29ce484222325ull;
};

const std::vector<BiomeType> kEveryBiome = {
    BiomeType::Ocean,  BiomeType::Plains, BiomeType::Forest,
    BiomeType::Desert, BiomeType::Tundra, BiomeType::Mountain,
    BiomeType::Ice};  // NOLINT(whitespace/indent_namespace)

entt::entity Spawn(WorldManager* WM, const Globe& G, uint32_t Tile, int Owner,
                   float Range) {
  return WM->CompFactory->SpawnUnit(SpawnUnitCommand(
      "det", "unit.gltf", "det_ent", G.GetTileSurfacePosition(Tile),
      G.GetTileSurfaceNormal(Tile), kEveryBiome, 100.f, Range, 20.f, Owner,
      2.f));
}

void Order(WorldManager* WM, const Globe& G, entt::entity Unit, uint32_t Tile,
           int Owner) {
  WM->CompFactory->CommandQueue->Enqueue(MoveUnitCommand(
      Unit, G.GetTileSurfacePosition(Tile), G.GetTileSurfaceNormal(Tile),
      G.GetTile(Tile).GetBiome(), Owner));
}
}  // namespace

TEST_CASE("Determinism - the test globe is the same on every platform") {
  const Globe& G = TestGlobe();
  Fnv1a Hash;
  for (uint32_t Id = 0; Id < G.GetTileCount(); ++Id) {
    const Tile& T = G.GetTile(Id);
    Hash.Add(G.GetTileSurfacePosition(Id));
    Hash.Add(G.GetTileSurfaceNormal(Id));
    Hash.Add(static_cast<uint64_t>(T.GetBiome()));
    for (uint8_t N = 0; N < T.GetNeighborCount(); ++N) {
      Hash.Add(T.GetNeighbor(N));
    }
  }
  // FindTileAt bins directions by latitude and longitude (DetMath)
  for (uint32_t Id = 0; Id < G.GetTileCount(); Id += 7) {
    Hash.Add(G.FindTileAt(G.GetTile(Id).GetCenter() + Vec3(0.01f, 0.f, 0.f)));
  }
  CHECK_EQ(Hash.Value(), 0x9733f2299718f943ull);
}

TEST_CASE("Determinism - two armies crossing the globe and fighting end the "
          "same on every platform") {
  DetachedRenderQueue NoRenderer;
  SimulationLinks Links = NoRenderer.Links();
  Links.World = &TestGlobe();
  WorldManager WM(Links);
  const Globe& G = TestGlobe();

  // one army round tile 0, the other round the tile opposite it, each sent
  // to the other's side, so they pass through each other on the way
  const uint32_t Home = 0;
  const uint32_t Away = G.FindTileAt(-G.GetTile(Home).GetCenter());
  const Vec3 HomeAt = G.GetTileSurfacePosition(Home);
  const float Step =
      (G.GetTileSurfacePosition(G.GetTile(Home).GetNeighbor(0)) - HomeAt)
          .Length();
  std::vector<entt::entity> Units;
  for (int Owner = 1; Owner <= 2; ++Owner) {
    const uint32_t Start = Owner == 1 ? Home : Away;
    const uint32_t Goal = Owner == 1 ? Away : Home;
    const Tile& Around = G.GetTile(Start);
    for (uint8_t N = 0; N < Around.GetNeighborCount(); ++N) {
      const entt::entity Unit =
          Spawn(&WM, G, Around.GetNeighbor(N), Owner, Step * 1.5f);
      WM.Step();
      Order(&WM, G, Unit, G.GetTile(Goal).GetNeighbor(N), Owner);
      Units.push_back(Unit);
    }
  }

  Fnv1a Hash;
  for (int Tick = 1; Tick <= 600; ++Tick) {
    WM.Step();
    if (Tick % 50 == 0) {
      Hash.Add(HashSimulation(WM.GetRegistry()));
    }
  }

  // the run is only worth pinning if it moved and fought
  int Hurt = 0;
  int Moved = 0;
  for (const entt::entity Unit : Units) {
    if (!WM.GetRegistry().valid(Unit)) {
      ++Hurt;
      continue;
    }
    Hurt += WM.GetRegistry().get<HealthComponent>(Unit).Health < 100.f;
    Moved += WM.GetRegistry().get<TransformComponent>(Unit).Position !=
             G.GetTileSurfacePosition(Home);
  }
  CHECK_GT(Hurt, 0);
  CHECK_GT(Moved, 0);
  CHECK_EQ(Hash.Value(), 0x8ceacf9a9e8a96f5ull);
}
