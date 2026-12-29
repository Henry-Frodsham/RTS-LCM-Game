// Copyright (c) 2026 Henry Frodsham
#include "sim/Globe.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <limits>
#include <unordered_map>
#include <utility>
#include <vector>

#include "FastNoiseLite.h"
#include "core/DetMath.h"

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

using VertexCache = std::unordered_map<Vec3, uint32_t, Vec3Hasher, Vec3Equal>;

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
      return Colour{0.05f, 0.17f, 0.32f};
    case BiomeType::Plains:
      return Colour{0.36f, 0.45f, 0.22f};
    case BiomeType::Forest:
      return Colour{0.16f, 0.30f, 0.14f};
    case BiomeType::Desert:
      return Colour{0.72f, 0.62f, 0.45f};
    case BiomeType::Tundra:
      return Colour{0.55f, 0.55f, 0.50f};
    case BiomeType::Mountain:
      return Colour{0.42f, 0.38f, 0.35f};
    case BiomeType::Ice:
      return Colour{0.93f, 0.95f, 0.97f};
    case BiomeType::Jungle:
      return Colour{0.09f, 0.26f, 0.13f};
    case BiomeType::Swamp:
      return Colour{0.24f, 0.30f, 0.20f};
    case BiomeType::Steppe:
      return Colour{0.55f, 0.50f, 0.32f};
    case BiomeType::Hills:
      return Colour{0.38f, 0.38f, 0.24f};
    default:
      return Colour{1.f, 1.f, 1.f};
  }
}

// a build reports its progress in stages, and a caller that does not care
// hands in nothing at all, so every report goes through here rather than each
// stage repeating the same check
void Report(const Globe::ProgressCallback& OnProgress, float Fraction) {
  if (OnProgress) {
    OnProgress(Fraction);
  }
}

FastNoiseLite MakeNoise(unsigned int Seed, float Frequency, int Octaves) {
  FastNoiseLite Noise;
  Noise.SetSeed(static_cast<int>(Seed));
  Noise.SetNoiseType(FastNoiseLite::NoiseType_OpenSimplex2);
  Noise.SetFractalType(FastNoiseLite::FractalType_FBm);
  Noise.SetFractalOctaves(Octaves);
  Noise.SetFrequency(Frequency);
  return Noise;
}

// shared by Generate and BuildVisualMeshData, so the render-only vertices
// between tiles sample the exact fields the tiles themselves were given
struct ClimateNoise {
  FastNoiseLite Elevation;
  FastNoiseLite Moisture;
  FastNoiseLite Warmth;  // bends the climate bands so they aren't rings

  explicit ClimateNoise(unsigned int Seed)
      : Elevation(MakeNoise(Seed, 1.6f, 4)),
        Moisture(MakeNoise(Seed + 1, 2.2f, 3)),
        Warmth(MakeNoise(Seed + 2, 3.f, 2)) {}
};

struct Climate {
  float Temperature;
  BiomeType Biome;
};

// 0 on the equator, 1 at either pole
float LatitudeFraction(const Vec3& Dir) {
  return std::abs(DetMath::Asin(std::clamp(Dir.y, -1.f, 1.f))) /
         (kPi * 0.5f);
}

// warm at the equator and cold at the poles and up high. rain comes from
// noise, less of it in a belt around 25 degrees, where hot dry deserts form
// the way the Sahara does, while the cooler latitudes past it stay green
Climate ClimateAt(const ClimateNoise& Noise, const Vec3& Dir,
                  float Elevation) {
  constexpr float kLapseRate = 0.4f;  // cooling per unit of land height
  constexpr float kWarmthJitter = 0.1f;
  constexpr float kDryBeltLatitude = 0.28f;
  constexpr float kDryBeltHalfWidth = 0.15f;
  constexpr float kDryBeltStrength = 0.35f;

  constexpr float kIceBelow = 0.15f;
  constexpr float kTundraBelow = 0.3f;
  constexpr float kMountainAbove = 0.65f;
  constexpr float kHillsAbove = 0.4f;
  constexpr float kDesertAbove = 0.5f;
  constexpr float kDesertMoistureBelow = 0.3f;
  constexpr float kJungleAbove = 0.7f;
  constexpr float kJungleMoistureAbove = 0.5f;
  constexpr float kSwampBelow = 0.12f;  // low ground only, where water lies
  constexpr float kSwampMoistureAbove = 0.62f;
  constexpr float kForestMoistureAbove = 0.55f;
  constexpr float kSteppeMoistureBelow = 0.38f;

  const float Latitude = LatitudeFraction(Dir);
  const float Temperature =
      1.f - Latitude - kLapseRate * std::max(0.f, Elevation) +
      kWarmthJitter * Noise.Warmth.GetNoise(Dir.x, Dir.y, Dir.z);

  const float FromBelt = (Latitude - kDryBeltLatitude) / kDryBeltHalfWidth;
  const float Moisture =
      0.5f + 0.5f * Noise.Moisture.GetNoise(Dir.x, Dir.y, Dir.z) -
      kDryBeltStrength * std::max(0.f, 1.f - FromBelt * FromBelt);

  BiomeType Biome = BiomeType::Plains;
  if (Temperature < kIceBelow) {
    Biome = BiomeType::Ice;
  } else if (Elevation < 0.f) {
    Biome = BiomeType::Ocean;
  } else if (Elevation > kMountainAbove) {
    Biome = BiomeType::Mountain;
  } else if (Temperature < kTundraBelow) {
    Biome = BiomeType::Tundra;
  } else if (Temperature > kDesertAbove && Moisture < kDesertMoistureBelow) {
    Biome = BiomeType::Desert;
  } else if (Elevation > kHillsAbove) {
    Biome = BiomeType::Hills;
  } else if (Temperature > kJungleAbove && Moisture > kJungleMoistureAbove) {
    Biome = BiomeType::Jungle;
  } else if (Elevation < kSwampBelow && Moisture > kSwampMoistureAbove) {
    Biome = BiomeType::Swamp;
  } else if (Moisture > kForestMoistureAbove) {
    Biome = BiomeType::Forest;
  } else if (Moisture < kSteppeMoistureBelow) {
    Biome = BiomeType::Steppe;
  }
  return Climate{Temperature, Biome};
}

// one noise field per deposit, seeded apart from the climate's and from each
// other. shared by Generate and BuildVisualMeshData as ClimateNoise is
struct DepositNoise {
  std::vector<FastNoiseLite> Fields;

  DepositNoise(unsigned int Seed, const std::vector<DepositSpec>& Deposits) {
    constexpr unsigned int kSeedOffset = 100;
    constexpr int kOctaves = 2;
    for (std::size_t i = 0; i < Deposits.size(); ++i) {
      Fields.push_back(MakeNoise(Seed + kSeedOffset + static_cast<unsigned>(i),
                                 Deposits[i].Frequency, kOctaves));
    }
  }
};

// how much of the noise's range a deposit uses: the field rarely reaches its
// ends, so it is stretched for the richest and poorest ground to be found
constexpr float kRichnessContrast = 1.6f;

// Deposit's raw richness (kNoDeposit, or a percent) at Dir, whose biome is
// Biome: its poorest percent to its richest across the field, neutral at its
// middle
uint8_t RichnessAt(const DepositSpec& Deposit, const FastNoiseLite& Field,
                   const Vec3& Dir, BiomeType Biome) {
  if (!MaskAllows(Deposit.Biomes, Biome)) return kNoDeposit;
  const float Level = std::clamp(
      Field.GetNoise(Dir.x, Dir.y, Dir.z) * kRichnessContrast, -1.f, 1.f);
  const float Reach = static_cast<float>(
      Level >= 0.f ? Deposit.Rich - kNeutralRichness
                   : kNeutralRichness - Deposit.Poor);
  return static_cast<uint8_t>(
      std::lround(static_cast<float>(kNeutralRichness) + Reach * Level));
}

float SurfaceScale(float Elevation) {
  return 1.f + std::max(0.f, Elevation) * Globe::kHeightScale;
}

// The barycentric walk doesn't guarantee consistent winding, so force every
// face to wind outward (normal pointing away from the globe centre) -
// otherwise you'll get inside-out lighting/culling.
void WindOutward(GeodesicMesh& Mesh) {
  for (auto& Face : Mesh.Faces) {
    const Vec3& A = Mesh.Vertices[Face[0]];
    const Vec3& B = Mesh.Vertices[Face[1]];
    const Vec3& C = Mesh.Vertices[Face[2]];
    if ((B - A).Cross(C - A).Dot(A + B + C) < 0.f) {
      std::swap(Face[1], Face[2]);
    }
  }
}

// Splits every face of Coarse into Refinement^2 faces. Vertex i of the
// result is vertex i of Coarse; points along a shared edge are generated
// once, from the edge's lower-indexed end, so neighbouring faces stitch
// without cracks.
GeodesicMesh RefineMesh(const GeodesicMesh& Coarse, unsigned int Refinement,
                        const Globe::ProgressCallback& OnProgress) {
  const unsigned int R = Refinement;
  GeodesicMesh Fine;
  Fine.Vertices = Coarse.Vertices;
  Fine.Faces.reserve(Coarse.Faces.size() * R * R);

  // first of the R - 1 interior vertices of edge (low, high)
  std::unordered_map<uint64_t, uint32_t> EdgeStart;
  const auto EdgeVertex = [&](uint32_t A, uint32_t B, unsigned int Step) {
    if (Step == 0) return A;
    if (Step == R) return B;
    if (A > B) {
      std::swap(A, B);
      Step = R - Step;
    }
    const uint64_t Key = (static_cast<uint64_t>(A) << 32) | B;
    auto It = EdgeStart.find(Key);
    if (It == EdgeStart.end()) {
      It = EdgeStart.emplace(Key, static_cast<uint32_t>(Fine.Vertices.size()))
               .first;
      for (unsigned int S = 1; S < R; ++S) {
        Fine.Vertices.push_back(
            (Coarse.Vertices[A] * static_cast<float>(R - S) +
             Coarse.Vertices[B] * static_cast<float>(S))
                .Normalised());
      }
    }
    return It->second + Step - 1;
  };

  constexpr size_t kReportEvery = 4096;
  for (size_t F = 0; F < Coarse.Faces.size(); ++F) {
    const auto& Face = Coarse.Faces[F];
    // point (I, J) has weights (I, J, R - I - J) on the face's corners
    std::vector<std::vector<uint32_t>> Grid(R + 1);
    for (unsigned int I = 0; I <= R; ++I) {
      Grid[I].resize(R - I + 1);
      for (unsigned int J = 0; J <= R - I; ++J) {
        const unsigned int K = R - I - J;
        uint32_t Id;
        if (K == 0) {
          Id = EdgeVertex(Face[0], Face[1], J);
        } else if (I == 0) {
          Id = EdgeVertex(Face[1], Face[2], K);
        } else if (J == 0) {
          Id = EdgeVertex(Face[0], Face[2], K);
        } else {
          Id = static_cast<uint32_t>(Fine.Vertices.size());
          Fine.Vertices.push_back(
              (Coarse.Vertices[Face[0]] * static_cast<float>(I) +
               Coarse.Vertices[Face[1]] * static_cast<float>(J) +
               Coarse.Vertices[Face[2]] * static_cast<float>(K))
                  .Normalised());
        }
        Grid[I][J] = Id;
      }
    }
    for (unsigned int I = 0; I < R; ++I) {
      for (unsigned int J = 0; J < R - I; ++J) {
        Fine.Faces.push_back({Grid[I][J], Grid[I + 1][J], Grid[I][J + 1]});
        if (J < R - I - 1) {
          Fine.Faces.push_back(
              {Grid[I + 1][J], Grid[I + 1][J + 1], Grid[I][J + 1]});
        }
      }
    }
    if (F % kReportEvery == 0) {
      Report(OnProgress, static_cast<float>(F) /
                             static_cast<float>(Coarse.Faces.size()));
    }
  }

  WindOutward(Fine);
  return Fine;
}

// what each stage of Generate is worth, as a share of the whole. the
// subdivision walk dominates at any usable frequency, so the bar is not left
// sitting still through it while the cheap stages each take a quarter
constexpr float kSubdivisionShare = 0.55f;
constexpr float kTilingShare = 0.2f;
constexpr float kSpatialIndexShare = 0.05f;

}  // namespace

Globe::Globe() : Center(Vec3::Zero()), Radius(1.f) {}

float Globe::GetTileSpacing() const {
  if (Tiles.empty()) return 0.f;
  // hexagons of area A are sqrt(2 A / sqrt(3)) apart, and the tiles share the
  // sphere's 4 pi: 4 pi * 2 / sqrt(3)
  constexpr float kSharedOut = 14.510395f;
  return Radius * std::sqrt(kSharedOut / static_cast<float>(Tiles.size()));
}

void Globe::Generate(unsigned int subdivisionFreq, unsigned int seed,
                     const ProgressCallback& OnProgress,
                     std::vector<DepositSpec> NewDeposits) {
  Deposits = std::move(NewDeposits);
  VisualMesh = BuildSubdividedIcosahedron(
      subdivisionFreq, [&OnProgress](float Stage) {
        Report(OnProgress, Stage * kSubdivisionShare);
      });

  BuildTilesFromMesh(VisualMesh);
  Report(OnProgress, kSubdivisionShare + kTilingShare);

  BuildTileSpatialIndex();
  Report(OnProgress, kSubdivisionShare + kTilingShare + kSpatialIndexShare);

  AssignElevationAndBiome(seed);
  AssignRichness();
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
  // turned about z so vertices 1 and 2 sit on the poles, giving each pole a
  // tile of its own
  const float Hyp = std::sqrt(1.f + kPhi * kPhi);
  const float Cos = kPhi / Hyp;
  const float Sin = 1.f / Hyp;
  for (auto& v : baseVerts) {
    v = Vec3(v.x * Cos - v.y * Sin, v.x * Sin + v.y * Cos, v.z).Normalised();
  }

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

  WindOutward(mesh);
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
  }
}

void Globe::AssignElevationAndBiome(unsigned int seed) {
  ElevationSeed = seed;
  const ClimateNoise Noise(seed);
  for (Tile& tile : Tiles) {
    const Vec3& dir = tile.GetCenter();
    const float elevation =
        Noise.Elevation.GetNoise(dir.x, dir.y, dir.z);  // ~[-1, 1]
    const Climate climate = ClimateAt(Noise, dir, elevation);
    tile.SetElevation(elevation);
    tile.SetTemperature(climate.Temperature);
    tile.SetBiome(climate.Biome);
  }
}

void Globe::AssignRichness() {
  const DepositNoise Noise(ElevationSeed, Deposits);
  TileRichness.assign(Deposits.size(), std::vector<uint8_t>(Tiles.size()));
  for (std::size_t d = 0; d < Deposits.size(); ++d) {
    for (std::size_t t = 0; t < Tiles.size(); ++t) {
      const Tile& Here = Tiles[t];
      TileRichness[d][t] = RichnessAt(Deposits[d], Noise.Fields[d],
                                      Here.GetCenter(), Here.GetBiome());
    }
  }
}

uint8_t Globe::GetRawRichness(std::size_t Deposit, uint32_t Tile) const {
  if (Deposit >= TileRichness.size() || Tile >= Tiles.size()) {
    return kNoDeposit;
  }
  return TileRichness[Deposit][Tile];
}

int32_t Globe::GetRichness(std::size_t Deposit, uint32_t Tile) const {
  const uint8_t Raw = GetRawRichness(Deposit, Tile);
  return Raw == kNoDeposit ? kNeutralRichness : Raw;
}

uint32_t Globe::FindTileAt(const Vec3& directionFromCenter) const {
  return FindNearestTileFast(directionFromCenter.Normalised());
}

VisualMeshBufferData Globe::BuildVisualMeshData(
    unsigned int Refinement, const ProgressCallback& OnProgress) const {
  constexpr float kRefineShare = 0.5f;
  const GeodesicMesh Fine =
      RefineMesh(VisualMesh, std::max(1u, Refinement), [&OnProgress](float F) {
        Report(OnProgress, F * kRefineShare);
      });
  const ClimateNoise Noise(ElevationSeed);
  const DepositNoise Fields(ElevationSeed, Deposits);

  VisualMeshBufferData Result;
  Result.VertexCount = Fine.Vertices.size();
  Result.Positions.resize(Result.VertexCount * 3);
  Result.Colours.resize(Result.VertexCount * 3);
  Result.DepositCount = Deposits.size();
  Result.Richness.resize(Result.VertexCount * Deposits.size());
  for (size_t i = 0; i < Result.VertexCount; ++i) {
    const Vec3& dir = Fine.Vertices[i];
    // tile vertices keep the tile's own data, so the surface passes exactly
    // through every tile's GetTileSurfacePosition
    const bool IsTile = i < Tiles.size();
    const float elevation =
        IsTile ? Tiles[i].GetElevation()
               : Noise.Elevation.GetNoise(dir.x, dir.y, dir.z);
    const BiomeType biome = IsTile ? Tiles[i].GetBiome()
                                   : ClimateAt(Noise, dir, elevation).Biome;
    const Vec3 pos = Center + dir * (Radius * SurfaceScale(elevation));
    const Colour colour = BiomeToColour(biome);

    float* p = &Result.Positions[i * 3];
    p[0] = pos.x;
    p[1] = pos.y;
    p[2] = pos.z;
    float* c = &Result.Colours[i * 3];
    c[0] = colour.r;
    c[1] = colour.g;
    c[2] = colour.b;

    for (std::size_t d = 0; d < Deposits.size(); ++d) {
      Result.Richness[i * Deposits.size() + d] =
          IsTile ? TileRichness[d][i]
                 : RichnessAt(Deposits[d], Fields.Fields[d], dir, biome);
    }
  }

  Report(OnProgress, 0.9f);

  Result.IndexData.reserve(Fine.Faces.size() * 3);
  for (const auto& Face : Fine.Faces) {
    Result.IndexData.insert(Result.IndexData.end(), Face.begin(), Face.end());
  }

  Report(OnProgress, 1.f);
  return Result;
}

void LensedColours(const VisualMeshBufferData& Mesh,
                   const std::vector<DepositSpec>& Deposits, int32_t Lens,
                   std::vector<float>* Out) {
  *Out = Mesh.Colours;
  if (Lens < 0 || static_cast<std::size_t>(Lens) >= Deposits.size() ||
      Mesh.DepositCount != Deposits.size()) {
    return;
  }
  const std::size_t Which = static_cast<std::size_t>(Lens);
  // where there is a deposit the colour is the deposit's by richness, which
  // takes 256 values, and not the biome's: worked out once each
  std::array<LensColour, 256> ByRichness;
  for (std::size_t Richness = 0; Richness < ByRichness.size(); ++Richness) {
    ByRichness[Richness] = LensColourFor(
        Deposits[Which], static_cast<uint8_t>(Richness), {0.f, 0.f, 0.f});
  }
  for (std::size_t i = 0; i < Mesh.VertexCount; ++i) {
    float* c = &(*Out)[i * 3];
    const uint8_t Richness = Mesh.Richness[i * Mesh.DepositCount + Which];
    const LensColour Lit = Richness == kNoDeposit
                               ? LensColourFor(Deposits[Which], Richness,
                                               {c[0], c[1], c[2]})
                               : ByRichness[Richness];
    c[0] = Lit.r;
    c[1] = Lit.g;
    c[2] = Lit.b;
  }
}

Globe::SurfaceSample Globe::SampleSurface(const Vec3& Direction) const {
  // the slope over about a refined triangle of the game's globe either side
  constexpr float kNormalStep = 0.002f;
  const ClimateNoise Noise(ElevationSeed);
  const auto At = [this, &Noise](const Vec3& Dir) {
    const Vec3 Unit = Dir.Normalised();
    const float Elevation = Noise.Elevation.GetNoise(Unit.x, Unit.y, Unit.z);
    return Center + Unit * (Radius * SurfaceScale(Elevation));
  };
  const Vec3 Dir = Direction.Normalised();
  const Vec3 Across = Dir.Perpendicular();
  const Vec3 Along = Dir.Cross(Across).Normalised();
  const Vec3 SlopeAcross = At(Dir + Across * kNormalStep) -
                           At(Dir - Across * kNormalStep);
  const Vec3 SlopeAlong =
      At(Dir + Along * kNormalStep) - At(Dir - Along * kNormalStep);
  Vec3 Normal = SlopeAcross.Cross(SlopeAlong).Normalised();
  if (Normal.Dot(Dir) < 0.f) Normal = -Normal;
  return {At(Dir), Normal};
}

Vec3 Globe::GetDisplacedVertexPosition(uint32_t VertexIndex) const {
  const Vec3& Dir = VisualMesh.Vertices[VertexIndex];
  const float Elevation = Tiles[VertexIndex].GetElevation();
  return Center + Dir * (Radius * SurfaceScale(Elevation));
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
  const float TileRadius = Radius * SurfaceScale(TileElevation);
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
      DetMath::Asin(std::clamp(UnitDir.y, -1.f, 1.f));     // [-pi/2, pi/2]
  const float Lon = DetMath::Atan2(UnitDir.z, UnitDir.x);  // [-pi, pi]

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
