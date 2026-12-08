// Copyright (c) 2026 Henry Frodsham
#include "Globe.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <unordered_map>

#include "FastNoiseLite.h"

namespace {

constexpr float kPhi = 1.6180339887498948482f;

struct Vec3Hasher {
  size_t operator()(const Vec3& v) const {
    constexpr float kScale = 100000.f;
    auto qx = static_cast<int64_t>(std::llround(v.x * kScale));
    auto qy = static_cast<int64_t>(std::llround(v.y * kScale));
    auto qz = static_cast<int64_t>(std::llround(v.z * kScale));
    size_t h = std::hash<int64_t>()(qx);
    h ^= std::hash<int64_t>()(qy) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    h ^= std::hash<int64_t>()(qz) + 0x9e3779b97f4a7c15ULL + (h << 6) + (h >> 2);
    return h;
  }
};

struct Vec3Equal {
  bool operator()(const Vec3& a, const Vec3& b) const {
    constexpr float kEpsilonSq = 1e-8f;
    return (a - b).SquaredLength() < kEpsilonSq;
  }
};

using VertexCache =
    std::unordered_map<Vec3, uint32_t, Vec3Hasher, Vec3Equal>;

uint32_t GetOrAddVertex(GeodesicMesh& mesh, VertexCache& cache,
                        Vec3 direction) {
  direction = direction.Normalised();
  auto it = cache.find(direction);
  if (it != cache.end()) return it->second;
  const uint32_t id = static_cast<uint32_t>(mesh.Vertices.size());
  mesh.Vertices.push_back(direction);
  cache.emplace(direction, id);
  return id;
}

struct Colour {
  float r;
  float g;
  float b;
};

Colour BiomeToColour(BiomeType biome) {
  switch (biome) {
    case BiomeType::Ocean:
      return Colour{0.10f, 0.30f, 0.55f};
    case BiomeType::Plains:
      return Colour{0.45f, 0.65f, 0.25f};
    case BiomeType::Forest:
      return Colour{0.15f, 0.45f, 0.15f};
    case BiomeType::Desert:
      return Colour{0.80f, 0.70f, 0.40f};
    case BiomeType::Tundra:
      return Colour{0.75f, 0.75f, 0.80f};
    case BiomeType::Mountain:
      return Colour{0.45f, 0.40f, 0.38f};
    default:
      return Colour{1.f, 1.f, 1.f};
  }
}

constexpr float kHeightScale =
    0.05f;  // max visual displacement, as a fraction of Radius

// a build reports its progress in stages, and a caller that does not care
// hands in nothing at all, so every report goes through here rather than each
// stage repeating the same check
void Report(const Globe::ProgressCallback& OnProgress, float Fraction) {
  if (OnProgress) {
    OnProgress(Fraction);
  }
}

// what each stage of Generate is worth, as a share of the whole. the
// subdivision walk dominates at any usable frequency, so the bar is not left
// sitting still through it while the cheap stages each take a quarter
constexpr float kSubdivisionShare = 0.55f;
constexpr float kTilingShare = 0.2f;
constexpr float kSpatialIndexShare = 0.05f;

}  // namespace

Globe::Globe() : Center(Vec3::Zero()), Radius(1.f) {}

void Globe::Generate(unsigned int subdivisionFreq, unsigned int seed,
                     const ProgressCallback& OnProgress) {
  VisualMesh = BuildSubdividedIcosahedron(
      subdivisionFreq, [&OnProgress](float Stage) {
        Report(OnProgress, Stage * kSubdivisionShare);
      });

  BuildTilesFromMesh(VisualMesh);
  Report(OnProgress, kSubdivisionShare + kTilingShare);

  BuildTileSpatialIndex();
  Report(OnProgress, kSubdivisionShare + kTilingShare + kSpatialIndexShare);

  AssignElevationAndBiome(seed);
  Report(OnProgress, 1.f);
}

GeodesicMesh Globe::BuildSubdividedIcosahedron(
    unsigned int subdivisionFreq, const ProgressCallback& OnProgress) const {
  GeodesicMesh mesh;
  const unsigned int freq = std::max(1u, subdivisionFreq);

  // 12 base icosahedron vertices.
  std::array<Vec3, 12> baseVerts = {{
      {-1, kPhi, 0},
      {1, kPhi, 0},
      {-1, -kPhi, 0},
      {1, -kPhi, 0},
      {0, -1, kPhi},
      {0, 1, kPhi},
      {0, -1, -kPhi},
      {0, 1, -kPhi},
      {kPhi, 0, -1},
      {kPhi, 0, 1},
      {-kPhi, 0, -1},
      {-kPhi, 0, 1},
  }};
  for (auto& v : baseVerts) v = v.Normalised();

  // 20 base icosahedron faces (standard indexing).
  static const std::array<std::array<uint32_t, 3>, 20> baseFaces = {{
      {0, 11, 5}, {0, 5, 1},  {0, 1, 7},   {0, 7, 10}, {0, 10, 11},
      {1, 5, 9},  {5, 11, 4}, {11, 10, 2}, {10, 7, 6}, {7, 1, 8},
      {3, 9, 4},  {3, 4, 2},  {3, 2, 6},   {3, 6, 8},  {3, 8, 9},
      {4, 9, 5},  {2, 4, 11}, {6, 2, 10},  {8, 6, 7},  {9, 8, 1},
  }};

  VertexCache cache;
  unsigned int FacesWalked = 0;
  for (const auto& face : baseFaces) {
    const Vec3& v0 = baseVerts[face[0]];
    const Vec3& v1 = baseVerts[face[1]];
    const Vec3& v2 = baseVerts[face[2]];

    // Barycentric grid over the face: point(i, j) has weights (i, j, k)
    // with i + j + k == freq.
    std::vector<std::vector<uint32_t>> grid(freq + 1);
    for (unsigned int i = 0; i <= freq; ++i) {
      grid[i].resize(freq - i + 1);
      for (unsigned int j = 0; j <= freq - i; ++j) {
        const unsigned int k = freq - i - j;
        const Vec3 point =
            (v0 * static_cast<float>(i) + v1 * static_cast<float>(j) +
             v2 * static_cast<float>(k)) /
            static_cast<float>(freq);
        grid[i][j] = GetOrAddVertex(mesh, cache, point);
      }
    }

    // Stitch the grid into freq^2 triangles.
    for (unsigned int i = 0; i < freq; ++i) {
      for (unsigned int j = 0; j <= freq - i - 1; ++j) {
        mesh.Faces.push_back({grid[i][j], grid[i + 1][j], grid[i][j + 1]});
        if (j < freq - i - 1) {
          mesh.Faces.push_back(
              {grid[i + 1][j], grid[i + 1][j + 1], grid[i][j + 1]});
        }
      }
    }

    FacesWalked++;
    Report(OnProgress, static_cast<float>(FacesWalked) /
                           static_cast<float>(baseFaces.size()));
  }

  // The barycentric walk above doesn't guarantee consistent winding, so
  // force every face to wind outward (normal pointing away from the globe
  // centre) - otherwise you'll get inside-out lighting/culling.
  for (auto& face : mesh.Faces) {
    const Vec3& a = mesh.Vertices[face[0]];
    const Vec3& b = mesh.Vertices[face[1]];
    const Vec3& c = mesh.Vertices[face[2]];
    const Vec3 centroid = (a + b + c) / 3.f;
    const Vec3 normal = (b - a).Cross(c - a);
    if (normal.Dot(centroid) < 0.f) {
      std::swap(face[1], face[2]);
    }
  }

  return mesh;
}

void Globe::BuildTilesFromMesh(const GeodesicMesh& mesh) {
  Tiles.assign(mesh.Vertices.size(), Tile());

  std::vector<std::vector<uint32_t>> adjacency(mesh.Vertices.size());
  auto addEdge = [&adjacency](uint32_t a, uint32_t b) {
    if (std::find(adjacency[a].begin(), adjacency[a].end(), b) ==
        adjacency[a].end()) {
      adjacency[a].push_back(b);
    }
  };

  for (const auto& face : mesh.Faces) {
    addEdge(face[0], face[1]);
    addEdge(face[1], face[0]);
    addEdge(face[1], face[2]);
    addEdge(face[2], face[1]);
    addEdge(face[2], face[0]);
    addEdge(face[0], face[2]);
  }

  for (size_t i = 0; i < Tiles.size(); ++i) {
    Tiles[i].SetCenter(mesh.Vertices[i]);
    for (uint32_t neighbor : adjacency[i]) {
      Tiles[i].AddNeighbor(neighbor);
    }

    const uint8_t count = Tiles[i].GetNeighborCount();
    if (count != 5 && count != 6) {
    }
  }
}

void Globe::AssignElevationAndBiome(unsigned int seed) {
  // Placeholder tuning constants - pull these from a ContinentPreset later.
  constexpr float kNoiseFrequency = 1.6f;
  constexpr int kOctaves = 4;
  constexpr float kSeaLevel = 0.0f;

  FastNoiseLite noise;
  noise.SetSeed(static_cast<int>(seed));
  noise.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2);
  noise.SetFractalType(FastNoiseLite::FractalType_FBm);
  noise.SetFractalOctaves(kOctaves);
  noise.SetFrequency(kNoiseFrequency);

  for (Tile& tile : Tiles) {
    const Vec3& dir = tile.GetCenter();
    const float elevation = noise.GetNoise(dir.x, dir.y, dir.z);  // ~[-1, 1]
    tile.SetElevation(elevation);

    if (elevation < kSeaLevel) {
      tile.SetBiome(BiomeType::Ocean);
      continue;
    }

    const float land = (elevation - kSeaLevel) / (1.f - kSeaLevel);
    if (land < 0.15f)
      tile.SetBiome(BiomeType::Plains);
    else if (land < 0.35f)
      tile.SetBiome(BiomeType::Forest);
    else if (land < 0.60f)
      tile.SetBiome(BiomeType::Desert);
    else if (land < 0.85f)
      tile.SetBiome(BiomeType::Tundra);
    else
      tile.SetBiome(BiomeType::Mountain);
  }
}

uint32_t Globe::FindTileAt(const Vec3& directionFromCenter) const {
  return FindNearestTileFast(directionFromCenter.Normalised());
}

VisualMeshBufferData Globe::BuildVisualMeshData(
    const ProgressCallback& OnProgress) const {
  VisualMeshBufferData Result;

  const size_t vertexCount = VisualMesh.Vertices.size();
  const size_t indexCount = VisualMesh.Faces.size() * 3;
  Result.VertexCount = vertexCount;

  Result.VertexData.resize(vertexCount * 9);  // pos3 + normal3 + colour3
  for (size_t i = 0; i < vertexCount; ++i) {
    const Vec3& dir = VisualMesh.Vertices[i];
    const float elevation = Tiles[i].GetElevation();
    const Vec3 pos =
        Center +
        dir * (Radius * (1.f + std::max(0.f, elevation) * kHeightScale));
    const Colour colour = BiomeToColour(Tiles[i].GetBiome());

    float* v = &Result.VertexData[i * 9];
    v[0] = pos.x;
    v[1] = pos.y;
    v[2] = pos.z;
    v[3] = dir.x;
    v[4] = dir.y;
    v[5] = dir.z;
    v[6] = colour.r;
    v[7] = colour.g;
    v[8] = colour.b;
  }

  Report(OnProgress, 0.5f);

  Result.IndexData.resize(indexCount);
  for (size_t f = 0; f < VisualMesh.Faces.size(); ++f) {
    Result.IndexData[f * 3 + 0] = VisualMesh.Faces[f][0];
    Result.IndexData[f * 3 + 1] = VisualMesh.Faces[f][1];
    Result.IndexData[f * 3 + 2] = VisualMesh.Faces[f][2];
  }

  Report(OnProgress, 1.f);

  return Result;
}

Vec3 Globe::GetDisplacedVertexPosition(uint32_t VertexIndex) const {
  const Vec3& Dir = VisualMesh.Vertices[VertexIndex];
  const float Elevation = Tiles[VertexIndex].GetElevation();
  return Center +
         Dir * (Radius * (1.f + std::max(0.f, Elevation) * kHeightScale));
}

GlobeRayHit Globe::CastRay(const SimRay& LocalRay) const {
  GlobeRayHit Result;
  const float ElevatedRadius = Radius * (1.f + kHeightScale);

  // the ray-sphere test also reports spheres behind the ray origin, with a
  // negative distance. Only hits at or ahead of the origin count.
  const auto HitAhead = [&LocalRay, this](float SphereRadius) {
    const RaySphereResult Hit =
        IntersectRaySphere(LocalRay, Center, SphereRadius);
    return std::pair<bool, float>(Hit.Hit && Hit.Distance >= 0.f,
                                  Hit.Distance);
  };

  const std::pair<bool, float> BoundsTest = HitAhead(ElevatedRadius);
  if (!BoundsTest.first) {
    return Result;  // DidHit stays false
  }

  const std::pair<bool, float> NominalHit = HitAhead(Radius);

  Vec3 ApproxDir;
  if (NominalHit.first) {
    ApproxDir = (LocalRay.PointAt(NominalHit.second) - Center).Normalised();
  } else {
    const Vec3 ToOrigin = LocalRay.Origin - Center;
    const float ClosestT = -ToOrigin.Dot(LocalRay.Direction);
    const Vec3 ClosestPoint = LocalRay.PointAt(std::max(0.f, ClosestT));
    ApproxDir = (ClosestPoint - Center).Normalised();
  }

  const uint32_t TileID = FindNearestTileFast(ApproxDir);
  if (TileID == InvalidTileID) {
    return Result;
  }

  const float TileElevation = Tiles[TileID].GetElevation();
  const float TileRadius =
      Radius * (1.f + std::max(0.f, TileElevation) * kHeightScale);
  const std::pair<bool, float> PreciseHit = HitAhead(TileRadius);

  if (!PreciseHit.first) {
    return Result;
  }

  Result.DidHit = true;
  Result.Distance = PreciseHit.second;
  Result.HitPoint = LocalRay.PointAt(PreciseHit.second);
  Result.TileID = TileID;
  Result.SurfaceNormal = ComputeApproximateNormal(TileID);
  Result.HitBiome = Tiles.at(TileID).GetBiome();

  return Result;
}

std::pair<int, int> Globe::DirectionToBin(const Vec3& UnitDir,
                                          int LonBins, int LatBins) {
  const float Lat =
      std::asin(std::clamp(UnitDir.y, -1.f, 1.f));     // [-pi/2, pi/2]
  const float Lon = std::atan2(UnitDir.z, UnitDir.x);  // [-pi, pi]

  int LonIdx = static_cast<int>((Lon + kPi) / (2.f * kPi) * LonBins);
  int LatIdx = static_cast<int>((Lat + kPi * 0.5f) / kPi * LatBins);
  LonIdx = std::clamp(LonIdx, 0, LonBins - 1);
  LatIdx = std::clamp(LatIdx, 0, LatBins - 1);
  return {LonIdx, LatIdx};
}

void Globe::BuildTileSpatialIndex() {
  const size_t TileCount = Tiles.size();

  // Aim for a handful of tiles per bucket on average. Longitude gets twice
  // as many bins as latitude since it spans 2*pi vs pi.
  SpatialIndex.LatBins =
      std::max(1, static_cast<int>(std::sqrt(TileCount / 2.0)));
  SpatialIndex.LonBins = SpatialIndex.LatBins * 2;
  SpatialIndex.Buckets.assign(
      static_cast<size_t>(SpatialIndex.LonBins) * SpatialIndex.LatBins, {});

  for (uint32_t i = 0; i < TileCount; ++i) {
    const auto [LonIdx, LatIdx] = DirectionToBin(
        Tiles[i].GetCenter(), SpatialIndex.LonBins, SpatialIndex.LatBins);
    SpatialIndex.Buckets[LatIdx * SpatialIndex.LonBins + LonIdx].push_back(i);
  }
}
uint32_t Globe::FindNearestTileFast(const Vec3& UnitDir) const {
  const int LonBins = SpatialIndex.LonBins;
  const int LatBins = SpatialIndex.LatBins;
  if (LonBins == 0 || LatBins == 0) return InvalidTileID;  // index not built

  const auto [CenterLon, CenterLat] = DirectionToBin(UnitDir, LonBins, LatBins);

  uint32_t Best = InvalidTileID;

  // 3x3 buckets covers the overwhelming majority of queries in one pass.
  // Widen only if that neighbourhood is empty - can happen in the sparser
  // longitude bins near the poles of the equirectangular grid.
  for (int Radius = 1; Radius <= std::max(LonBins, LatBins); Radius *= 2) {
    float BestDot = -2.f;
    Best = InvalidTileID;

    for (int dLat = -Radius; dLat <= Radius; ++dLat) {
      const int LatIdx = CenterLat + dLat;
      if (LatIdx < 0 || LatIdx >= LatBins) continue;

      for (int dLon = -Radius; dLon <= Radius; ++dLon) {
        int LonIdx = (CenterLon + dLon) % LonBins;
        if (LonIdx < 0) LonIdx += LonBins;

        for (uint32_t TileIdx :
             SpatialIndex.Buckets[LatIdx * LonBins + LonIdx]) {
          const float d = UnitDir.Dot(Tiles[TileIdx].GetCenter());
          if (d > BestDot) {
            BestDot = d;
            Best = TileIdx;
          }
        }
      }
    }
    if (Best != InvalidTileID) break;
  }

  return Best;
}
Vec3 Globe::ComputeApproximateNormal(uint32_t TileID) const {
  const Tile& T = Tiles[TileID];
  const uint8_t NeighborCount = T.GetNeighborCount();
  if (NeighborCount < 2) {
    return T.GetCenter();  // fall back to the radial direction
  }

  const Vec3 P0 = GetDisplacedVertexPosition(TileID);

  // Standard vertex-normal estimate: average the cross products of
  // consecutive neighbour edges. This picks up the terrain's local slope
  // from elevation without touching the global triangle list.
  Vec3 Accum = Vec3::Zero();
  for (uint8_t i = 0; i < NeighborCount; ++i) {
    const uint32_t NA = T.GetNeighbor(i);
    const uint32_t NB = T.GetNeighbor((i + 1) % NeighborCount);
    const Vec3 EdgeA = GetDisplacedVertexPosition(NA) - P0;
    const Vec3 EdgeB = GetDisplacedVertexPosition(NB) - P0;
    Accum += EdgeA.Cross(EdgeB);
  }
  Accum = Accum.Normalised();

  if (Accum.Dot(T.GetCenter()) < 0.f) Accum = -Accum;  // guard winding
  return Accum;
}
