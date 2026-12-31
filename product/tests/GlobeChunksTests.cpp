// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <vector>

#include "engine/render/OrbitCamera.h"
#include "render/GlobeChunks.h"

namespace {
constexpr float kRadius = 10.f;
constexpr float kSurface = kRadius * (1.f + Globe::kHeightScale);

// a small globe's mesh, with its hills
const VisualMeshBufferData& Uncut() {
  static const VisualMeshBufferData Mesh = [] {
    Globe World;
    World.SetTransform(Vec3::Zero(), kRadius);
    World.Generate(12, 1234);
    return World.BuildVisualMeshData(2);
  }();
  return Mesh;
}

Vec3 Corner(const VisualMeshBufferData& Mesh, std::size_t Index) {
  const float* V = &Mesh.Positions[Mesh.IndexData[Index] * 3];
  return Vec3(V[0], V[1], V[2]);
}

std::vector<std::array<uint32_t, 3>> TrianglesOf(
    const std::vector<uint32_t>& Indices) {
  std::vector<std::array<uint32_t, 3>> Out;
  for (std::size_t i = 0; i < Indices.size(); i += 3) {
    Out.push_back({Indices[i], Indices[i + 1], Indices[i + 2]});
  }
  std::sort(Out.begin(), Out.end());
  return Out;
}

ViewFrustum FrustumOf(const OrbitCamera& Camera) {
  constexpr float kAspect = 16.f / 9.f;
  return ViewFrustum::FromViewProjection(Camera.ViewProjection(kAspect));
}

// whether the ball of Ground's lowest height stands between Eye and Point
bool Hidden(const Vec3& Eye, const Vec3& Point, float Lowest) {
  const Vec3 Way = Point - Eye;
  const float Nearest =
      std::clamp(-Eye.Dot(Way) / Way.Dot(Way), 0.f, 1.f);
  return (Eye + Way * Nearest).Length() < Lowest;
}

bool Drawn(const std::vector<IndexRange>& Ranges, std::size_t Index) {
  return std::any_of(Ranges.begin(), Ranges.end(), [&](const IndexRange& R) {
    return Index >= R.First && Index < R.First + R.Count;
  });
}

std::size_t CountIn(const std::vector<IndexRange>& Ranges) {
  std::size_t Total = 0;
  for (const IndexRange& Range : Ranges) Total += Range.Count;
  return Total;
}
}  // namespace

TEST_CASE("SplitGlobe - every triangle is kept, wound as it was, in exactly "
          "one chunk") {
  VisualMeshBufferData Mesh = Uncut();
  const GlobeChunks Cut = SplitGlobe(&Mesh);
  CHECK(TrianglesOf(Mesh.IndexData) == TrianglesOf(Uncut().IndexData));
  CHECK_EQ(Cut.Chunks.size(), 6u * kGlobeChunksAcross * kGlobeChunksAcross);

  uint32_t Next = 0;
  for (const GlobeChunk& Chunk : Cut.Chunks) {
    CHECK_EQ(Chunk.FirstIndex, Next);
    CHECK_GT(Chunk.IndexCount, 0u);
    Next += Chunk.IndexCount;
    bool Inside = true;
    for (uint32_t i = Chunk.FirstIndex; i < Next; ++i) {
      Inside &= (Corner(Mesh, i) - Chunk.Middle).Length() <= Chunk.Radius;
    }
    CHECK(Inside);
  }
  CHECK_EQ(Next, Mesh.IndexData.size());
  CHECK_LT(Cut.Lowest, kRadius);
  CHECK_GT(Cut.Lowest, kRadius * 0.98f);
}

TEST_CASE("SplitGlobe - a mesh with nothing in it has no chunks, and draws "
          "nothing") {
  VisualMeshBufferData Empty;
  const GlobeChunks Cut = SplitGlobe(&Empty);
  CHECK(Cut.Chunks.empty());
  CHECK(VisibleGlobe(Cut, ViewFrustum(), Vec3::Zero(), Vec3(0.f, 0.f, 5.f))
            .empty());
}

TEST_CASE("VisibleGlobe - nothing in sight is left out, wherever the camera "
          "is, and most of what is out of sight is") {
  VisualMeshBufferData Mesh = Uncut();
  const GlobeChunks Cut = SplitGlobe(&Mesh);
  // the closest the game lets a camera be, its first distance, and further
  for (const float Distance : {1.3f, 1.4f, 2.5f, 6.f}) {
    CAPTURE(Distance);
    OrbitCamera Camera;
    Camera.SetClipDistances(kRadius * 0.02f, kRadius * 1000.f);
    Camera.SetDistanceLimits(kSurface * 1.3f, kSurface * 6.f);
    Camera.Init(Vec3::Zero(), kSurface * Distance);
    for (int Turn = 0; Turn < 24; ++Turn) {
      // round and round, from pole to pole and back
      Camera.Orbit(0.7f, Turn % 12 < 6 ? 0.5f : -0.5f, Vec3::Zero());
      const ViewFrustum Frustum = FrustumOf(Camera);
      const Vec3 Eye = Camera.Position();
      const std::vector<IndexRange> Ranges =
          VisibleGlobe(Cut, Frustum, Vec3::Zero(), Eye);
      int Missing = 0;
      for (std::size_t i = 0; i < Mesh.IndexData.size(); ++i) {
        const Vec3 Point = Corner(Mesh, i);
        if (Frustum.Intersects(Point, 0.f) &&
            !Hidden(Eye, Point, Cut.Lowest) && !Drawn(Ranges, i)) {
          ++Missing;
        }
      }
      CHECK_EQ(Missing, 0);
      CHECK_GT(CountIn(Ranges), 0u);
      CHECK_LT(CountIn(Ranges),
               Mesh.IndexData.size() * (Distance < 2.f ? 45 : 85) / 100);
      for (std::size_t i = 1; i < Ranges.size(); ++i) {
        CHECK_GT(Ranges[i].First, Ranges[i - 1].First + Ranges[i - 1].Count);
      }
    }
  }
}

TEST_CASE("VisibleGlobe - a globe standing elsewhere is seen the same, and "
          "one looked away from isn't drawn") {
  VisualMeshBufferData Mesh = Uncut();
  const GlobeChunks Cut = SplitGlobe(&Mesh);
  const Vec3 Centre(300.f, -40.f, 7.f);
  const auto Seen = [&](const Vec3& Orbited, const Vec3& Stands) {
    OrbitCamera Camera;
    Camera.SetClipDistances(kRadius * 0.02f, kRadius * 1000.f);
    Camera.SetDistanceLimits(kSurface * 1.3f, kSurface * 6.f);
    Camera.Init(Orbited, kSurface * 2.f);
    return CountIn(
        VisibleGlobe(Cut, FrustumOf(Camera), Stands, Camera.Position()));
  };
  const std::size_t Here = Seen(Vec3::Zero(), Vec3::Zero());
  CHECK_GT(Here, 0u);
  CHECK_EQ(Seen(Centre, Centre), Here);
  CHECK_EQ(Seen(Vec3::Zero(), Centre), 0u);
}

TEST_CASE("VisibleGlobe - from inside the planet nothing is over the "
          "horizon, and all of it in view is one range") {
  VisualMeshBufferData Mesh = Uncut();
  const GlobeChunks Cut = SplitGlobe(&Mesh);
  // planes with everything in front of them
  ViewFrustum Everything;
  Everything.Planes.fill(SimPlane(Vec3(0.f, 1.f, 0.f), kRadius * 10.f));
  const std::vector<IndexRange> Ranges =
      VisibleGlobe(Cut, Everything, Vec3::Zero(), Vec3::Zero());
  REQUIRE_EQ(Ranges.size(), 1u);
  CHECK_EQ(Ranges[0].First, 0u);
  CHECK_EQ(Ranges[0].Count, Mesh.IndexData.size());
}
