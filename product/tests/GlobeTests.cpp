// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <map>
#include <utility>

#include "sim/Globe.h"

TEST_CASE("Globe - default center is origin and radius is one before "
         "Generate") {
  Globe G;
  CHECK(G.GetCenter() == Vec3::Zero());
  CHECK(G.GetRadius() == 1.f);
}

TEST_CASE("Globe - Generate produces a non-zero tile count") {
  Globe G;
  G.Generate(2, 1234);
  CHECK_GT(G.GetTileCount(), 0);
}

TEST_CASE("Globe - every tile has either 5 or 6 neighbors") {
  Globe G;
  G.Generate(2, 1234);
  for (uint32_t i = 0; i < G.GetTileCount(); ++i) {
    const uint8_t Count = G.GetTile(i).GetNeighborCount();
    CHECK((Count == 5 || Count == 6));
  }
}

TEST_CASE("Globe - FindTileAt returns the tile owning that direction") {
  Globe G;
  G.Generate(3, 1234);
  const uint32_t SomeTile = G.GetTileCount() / 2;
  const uint32_t Found = G.FindTileAt(G.GetTile(SomeTile).GetCenter());
  CHECK(Found == SomeTile);
}

TEST_CASE("Globe - SetTransform updates center and radius") {
  Globe G;
  Vec3 NewCenter(1.f, 2.f, 3.f);
  G.SetTransform(NewCenter, 5.f);
  CHECK(G.GetCenter() == NewCenter);
  CHECK(G.GetRadius() == 5.f);
}

namespace {
Vec3 VertexPosition(const VisualMeshBufferData& Data, size_t Index) {
  const float* V = &Data.VertexData[Index * 9];
  return Vec3(V[0], V[1], V[2]);
}
}  // namespace

TEST_CASE("Globe - BuildVisualMeshData at refinement 1 is the tile mesh") {
  Globe G;
  G.Generate(2, 1234);
  VisualMeshBufferData Data = G.BuildVisualMeshData(1);
  CHECK(Data.VertexCount == G.GetTileCount());
  CHECK(Data.VertexData.size() == Data.VertexCount * 9);
  // an icosphere of frequency 2 has 20 * 2^2 faces
  CHECK_EQ(Data.IndexData.size(), 20 * 4 * 3);
}

TEST_CASE("Globe - BuildVisualMeshData treats refinement 0 as 1") {
  Globe G;
  G.Generate(2, 1234);
  CHECK(G.BuildVisualMeshData(0).IndexData ==
        G.BuildVisualMeshData(1).IndexData);
}

TEST_CASE("Globe - refinement splits each tile face into refinement^2") {
  Globe G;
  G.Generate(2, 1234);
  const VisualMeshBufferData Coarse = G.BuildVisualMeshData(1);
  const VisualMeshBufferData Fine = G.BuildVisualMeshData(3);
  CHECK_EQ(Fine.IndexData.size(), Coarse.IndexData.size() * 9);
  CHECK_GT(Fine.VertexCount, Coarse.VertexCount);
  CHECK(Fine.VertexData.size() == Fine.VertexCount * 9);
}

TEST_CASE("Globe - refined mesh passes through every tile surface position") {
  Globe G;
  G.SetTransform(Vec3::Zero(), 2.f);
  G.Generate(3, 1234);
  const VisualMeshBufferData Data = G.BuildVisualMeshData(3);
  for (uint32_t i = 0; i < G.GetTileCount(); ++i) {
    const Vec3 Delta = VertexPosition(Data, i) - G.GetTileSurfacePosition(i);
    CHECK(Delta.SquaredLength() < 1e-10f);
  }
}

TEST_CASE("Globe - refined mesh is watertight") {
  Globe G;
  G.Generate(3, 1234);
  const VisualMeshBufferData Data = G.BuildVisualMeshData(4);
  // every edge of a closed mesh is shared by exactly two faces; a crack along
  // a tile edge would leave edges used only once
  std::map<std::pair<uint32_t, uint32_t>, int> EdgeUses;
  for (size_t f = 0; f < Data.IndexData.size(); f += 3) {
    for (int e = 0; e < 3; ++e) {
      const uint32_t A = Data.IndexData[f + e];
      const uint32_t B = Data.IndexData[f + (e + 1) % 3];
      EdgeUses[{std::min(A, B), std::max(A, B)}]++;
    }
  }
  for (const auto& [Edge, Uses] : EdgeUses) {
    CHECK_EQ(Uses, 2);
  }
  // Euler characteristic of a sphere: V - E + F == 2
  const int64_t V = static_cast<int64_t>(Data.VertexCount);
  const int64_t E = static_cast<int64_t>(EdgeUses.size());
  const int64_t F = static_cast<int64_t>(Data.IndexData.size() / 3);
  CHECK_EQ(V - E + F, 2);
}

TEST_CASE("Globe - refined vertices stay between sea level and peak height") {
  Globe G;
  G.SetTransform(Vec3::Zero(), 3.f);
  G.Generate(4, 99);
  const VisualMeshBufferData Data = G.BuildVisualMeshData(3);
  bool AnyRaised = false;
  for (size_t i = 0; i < Data.VertexCount; ++i) {
    const float R = VertexPosition(Data, i).Length();
    CHECK(R >= 3.f - 1e-4f);
    CHECK(R <= 3.f * (1.f + Globe::kHeightScale) + 1e-4f);
    AnyRaised = AnyRaised || R > 3.f + 1e-3f;
  }
  CHECK(AnyRaised);
}

TEST_CASE("Globe - refined mesh is deterministic for a seed") {
  Globe A;
  Globe B;
  A.Generate(3, 777);
  B.Generate(3, 777);
  const VisualMeshBufferData DataA = A.BuildVisualMeshData(3);
  const VisualMeshBufferData DataB = B.BuildVisualMeshData(3);
  CHECK(DataA.VertexData == DataB.VertexData);
  CHECK(DataA.IndexData == DataB.IndexData);
}

TEST_CASE("Globe - CastRay hits a tile aimed at directly from outside") {
  Globe G;
  G.Generate(3, 1234);
  const uint32_t TargetTile = 0;
  const Vec3 Dir = G.GetTile(TargetTile).GetCenter().Normalised();

  // fire a ray from well outside the sphere straight back towards the centre
  SimRay Ray(Dir * 10.f, -Dir);
  GlobeRayHit Hit = G.CastRay(Ray);

  CHECK(Hit.DidHit);
  CHECK(Hit.TileID == TargetTile);
}

TEST_CASE("Globe - CastRay misses when the ray points away from the globe") {
  Globe G;
  G.Generate(2, 1234);
  SimRay Ray(Vec3(10.f, 0.f, 0.f), Vec3(1.f, 0.f, 0.f));
  GlobeRayHit Hit = G.CastRay(Ray);
  CHECK_FALSE(Hit.DidHit);
}
