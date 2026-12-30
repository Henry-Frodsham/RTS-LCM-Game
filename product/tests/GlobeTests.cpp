// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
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
  const float* V = &Data.Positions[Index * 3];
  return Vec3(V[0], V[1], V[2]);
}
}  // namespace

TEST_CASE("Globe - BuildVisualMeshData at refinement 1 is the tile mesh") {
  Globe G;
  G.Generate(2, 1234);
  VisualMeshBufferData Data = G.BuildVisualMeshData(1);
  CHECK(Data.VertexCount == G.GetTileCount());
  CHECK(Data.Positions.size() == Data.VertexCount * 3);
  CHECK(Data.Colours.size() == Data.VertexCount * 3);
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
  CHECK(Fine.Positions.size() == Fine.VertexCount * 3);
  CHECK(Fine.Colours.size() == Fine.VertexCount * 3);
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
  CHECK(DataA.Positions == DataB.Positions);
  CHECK(DataA.Colours == DataB.Colours);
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

TEST_CASE("Globe - CastRay hits the ground as it is drawn, on the tile at the "
          "point it hit, right out to the edge of the globe") {
  Globe G;
  G.Generate(40, 1234);
  const float Radius = G.GetRadius();
  int Hits = 0;
  int Misses = 0;
  int HighNearEdge = 0;
  for (int Row = -56; Row <= 56; ++Row) {
    for (int Column = -56; Column <= 56; ++Column) {
      // a grid of parallel rays that reaches past the highest ground
      const Vec3 From(Radius * 0.02f * static_cast<float>(Column),
                      Radius * 0.02f * static_cast<float>(Row), Radius * 3.f);
      const float Out = Vec3(From.x, From.y, 0.f).Length() / Radius;
      const SimRay Ray(From, Vec3(0.f, 0.f, -1.f));
      const GlobeRayHit Hit = G.CastRay(Ray);
      if (!Hit.DidHit) {
        ++Misses;
        // nothing is lower than the sea
        CHECK_GT(Out, 0.999f);
        continue;
      }
      ++Hits;
      const Vec3 Ground = G.SampleSurface(Hit.HitPoint).Position;
      CHECK_LT((Ground - Hit.HitPoint).Length(), Radius * 0.0005f);
      CHECK_LT((Ray.PointAt(Hit.Distance) - Hit.HitPoint).Length(),
               Radius * 0.0001f);
      CHECK_EQ(Hit.TileID, G.FindTileAt(Hit.HitPoint));
      CHECK_EQ(Hit.HitBiome, G.GetTile(Hit.TileID).GetBiome());
      HighNearEdge += Out > 0.9f && Ground.Length() > Radius * 1.02f;
    }
  }
  CHECK_GT(Hits, 0);
  CHECK_GT(Misses, 0);
  // where a flat globe's tile would be the wrong one
  CHECK_GT(HighNearEdge, 0);
}

TEST_CASE("Globe - CastRay misses when the ray points away from the globe") {
  Globe G;
  G.Generate(2, 1234);
  SimRay Ray(Vec3(10.f, 0.f, 0.f), Vec3(1.f, 0.f, 0.f));
  GlobeRayHit Hit = G.CastRay(Ray);
  CHECK_FALSE(Hit.DidHit);
}

TEST_CASE("Globe - each pole has a tile of its own, capped with ice") {
  for (const unsigned int Freq : {1u, 2u, 7u}) {
    CAPTURE(Freq);
    Globe G;
    G.Generate(Freq, 1234);
    for (const Vec3 Pole : {Vec3::UnitY(), -Vec3::UnitY()}) {
      const uint32_t Id = G.FindTileAt(Pole);
      REQUIRE(Id != InvalidTileID);
      CHECK((G.GetTile(Id).GetCenter() - Pole).SquaredLength() < 1e-10f);
      CHECK(G.GetTile(Id).GetBiome() == BiomeType::Ice);
    }
  }
}

namespace {
// mean of Value over the tiles whose latitude, as |y|, is in [Low, High)
template <typename F>
float MeanInBand(const Globe& G, float Low, float High, F Value) {
  float Sum = 0.f;
  int Count = 0;
  for (uint32_t i = 0; i < G.GetTileCount(); ++i) {
    const float AbsY = std::abs(G.GetTile(i).GetCenter().y);
    if (AbsY >= Low && AbsY < High) {
      Sum += Value(G.GetTile(i));
      ++Count;
    }
  }
  REQUIRE_GT(Count, 0);
  return Sum / static_cast<float>(Count);
}
}  // namespace

TEST_CASE("Globe - temperature falls from the equator to the poles") {
  Globe G;
  G.Generate(20, 4321);
  const auto Temperature = [](const Tile& T) { return T.GetTemperature(); };
  // |y| bands: within ~12 degrees, ~30-45, ~65 and up
  const float Equator = MeanInBand(G, 0.f, 0.2f, Temperature);
  const float Middle = MeanInBand(G, 0.5f, 0.7f, Temperature);
  const float Polar = MeanInBand(G, 0.9f, 1.01f, Temperature);
  CHECK_GT(Equator, Middle);
  CHECK_GT(Middle, Polar);
}

TEST_CASE("Globe - higher ground at the same latitude is colder") {
  Globe G;
  G.Generate(40, 4321);
  // within ~17 degrees of the equator: sea against high land
  float Sum[2] = {0.f, 0.f};
  int Count[2] = {0, 0};
  for (uint32_t i = 0; i < G.GetTileCount(); ++i) {
    const Tile& T = G.GetTile(i);
    if (std::abs(T.GetCenter().y) >= 0.3f) continue;
    if (T.GetElevation() < 0.f || T.GetElevation() > 0.35f) {
      const int High = T.GetElevation() > 0.35f ? 1 : 0;
      Sum[High] += T.GetTemperature();
      ++Count[High];
    }
  }
  REQUIRE_GT(Count[0], 0);
  REQUIRE_GT(Count[1], 0);
  CHECK_GT(Sum[0] / Count[0], Sum[1] / Count[1]);
}

TEST_CASE("Globe - ice stays near the poles") {
  for (const unsigned int Seed : {1u, 99u, 4321u}) {
    CAPTURE(Seed);
    Globe G;
    G.Generate(20, Seed);
    for (uint32_t i = 0; i < G.GetTileCount(); ++i) {
      if (G.GetTile(i).GetBiome() == BiomeType::Ice) {
        // nowhere within 30 degrees of the equator
        CHECK(std::abs(G.GetTile(i).GetCenter().y) > 0.5f);
      }
    }
  }
}

TEST_CASE("Globe - deserts gather in the subtropics, not the cool "
          "latitudes past them") {
  Globe G;
  G.Generate(40, 4321);
  const auto DesertShareOfLand = [&G](float Low, float High) {
    int Land = 0;
    int Desert = 0;
    for (uint32_t i = 0; i < G.GetTileCount(); ++i) {
      const Tile& T = G.GetTile(i);
      const float AbsY = std::abs(T.GetCenter().y);
      if (AbsY < Low || AbsY >= High || !T.IsLand()) continue;
      ++Land;
      Desert += T.GetBiome() == BiomeType::Desert ? 1 : 0;
    }
    REQUIRE_GT(Land, 0);
    return static_cast<float>(Desert) / static_cast<float>(Land);
  };
  // ~15-35 degrees (Sahara-like) against ~45-60 (Europe-like)
  const float Subtropics = DesertShareOfLand(0.26f, 0.57f);
  const float CoolBelt = DesertShareOfLand(0.7f, 0.87f);
  CHECK_GT(Subtropics, 0.f);
  CHECK_GT(Subtropics, CoolBelt * 3.f);
}

TEST_CASE("Globe - a seed's climate is the same every time") {
  Globe A;
  Globe B;
  A.Generate(10, 555);
  B.Generate(10, 555);
  REQUIRE_EQ(A.GetTileCount(), B.GetTileCount());
  for (uint32_t i = 0; i < A.GetTileCount(); ++i) {
    CHECK_EQ(A.GetTile(i).GetTemperature(), B.GetTile(i).GetTemperature());
    CHECK(A.GetTile(i).GetBiome() == B.GetTile(i).GetBiome());
  }
}
