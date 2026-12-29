// Copyright (c) 2026 Henry Frodsham
#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <utility>
#include <vector>

#include "core/SimMath.h"
#include "sim/Deposits.h"
#include "sim/Tile.h"


struct GeodesicMesh {
  std::vector<Vec3> Vertices;         // unit-sphere directions
  std::vector<std::array<uint32_t, 3>> Faces;  // indices into Vertices
  GeodesicMesh(std::vector<Vec3> Vert,
               std::vector<std::array<uint32_t, 3>> Fcs)
      : Vertices(Vert), Faces(Fcs) {}
  GeodesicMesh() {}
};

struct GlobeRayHit {
  bool DidHit;
  float Distance;
  Vec3 HitPoint;         // local (globe) space
  Vec3 SurfaceNormal;  // local (globe) space
  uint32_t TileID;
  BiomeType HitBiome;
  GlobeRayHit()
      : DidHit(false),
        Distance(0.f),
        HitPoint(Vec3::Zero()),
        SurfaceNormal(Vec3::UnitY()),
        TileID(InvalidTileID),
        HitBiome(BiomeType::Ocean){}
};


struct TileSpatialIndex {
  int LonBins = 0;
  int LatBins = 0;
  std::vector<std::vector<uint32_t>> Buckets;  // size LonBins * LatBins
};

// Plain-data staging buffers for the globe's visual mesh, laid out exactly
// as the renderer needs them for upload. Building this only touches
// Globe/Tile state and plain containers, so it can run on a worker thread.
// Handing it to the GPU is the renderer's job (GlobeInterface), on the
// main thread.
struct VisualMeshBufferData {
  // 3 floats a vertex each, in separate buffers because the renderer draws
  // the positions as they are and repaints the colours with the lens. the
  // normals aren't kept: no shader reads them
  std::vector<float> Positions;
  std::vector<float> Colours;  // as the biomes colour them
  std::vector<uint32_t> IndexData;   // 3 per face
  size_t VertexCount = 0;
  // each vertex's richness in each deposit, as Globe::GetDeposits lists
  // them: Richness[Vertex * DepositCount + Deposit], kNoDeposit where its
  // biome holds none. what the lens draws
  std::vector<uint8_t> Richness;
  size_t DepositCount = 0;
};

// Mesh's colours with each replaced by how rich that vertex is in
// Deposits[Lens] (LensColourFor), the biomes' colours darkened where it holds
// none, written to Out (which is resized, and may be reused between calls).
// Mesh's colours as they were for a Lens outside Deposits
void LensedColours(const VisualMeshBufferData& Mesh,
                   const std::vector<DepositSpec>& Deposits, int32_t Lens,
                   std::vector<float>* Out);

class Globe {
 public:
  // reports how far through a stage the build is, as a fraction of that
  // stage. called from whichever thread the build is running on, so a
  // handler has to be safe to call from a worker
  using ProgressCallback = std::function<void(float)>;

  Globe();

  // Builds the tile/geometry data for the globe. Pure CPU work with no
  // renderer involved, so this is safe to run off the main thread - e.g. on
  // a worker thread while the main thread keeps ticking.
  // Deposits are the patches of richer and poorer ground laid over the
  // tiles, from the same seed on every machine
  void Generate(unsigned int subdivisionFreq, unsigned int seed,
                const ProgressCallback& OnProgress = {},
                std::vector<DepositSpec> Deposits = {});

  const std::vector<DepositSpec>& GetDeposits() const { return Deposits; }
  // the percent of normal output Tile's ground gives a building working
  // Deposit: kNeutralRichness where its biome holds none of it, and for a
  // deposit or tile there is none of
  int32_t GetRichness(std::size_t Deposit, uint32_t Tile) const;
  // Tile's raw richness, kNoDeposit where its biome holds none of Deposit
  uint8_t GetRawRichness(std::size_t Deposit, uint32_t Tile) const;

  // max visual displacement of the highest terrain, as a fraction of Radius
  static constexpr float kHeightScale = 0.10f;

  // Prepares the visual mesh's vertex/index data as plain buffers. Reads
  // only Globe/Tile state, so - like Generate() - this is safe to run off
  // the main thread once Generate() has completed.
  // Refinement splits each tile triangle into Refinement^2 render-only
  // triangles whose height and colour are sampled from the same elevation
  // field the tiles were, so coastlines and biome borders are smoother than
  // the tile grid without adding tiles. The tile vertices stay exactly where
  // GetTileSurfacePosition puts them. 0 is treated as 1 (the bare tile mesh).
  VisualMeshBufferData BuildVisualMeshData(
      unsigned int Refinement, const ProgressCallback& OnProgress = {}) const;

  uint32_t GetTileCount() const { return static_cast<uint32_t>(Tiles.size()); }
  const Tile& GetTile(uint32_t id) const { return Tiles[id]; }
  Tile& GetTile(uint32_t id) { return Tiles[id]; }

  uint32_t FindTileAt(const Vec3& directionFromCenter) const;

  // globe-local surface position/normal for a tile, elevation-displaced the
  // same way the visual mesh and CastRay's hit results are - used by
  // Pathfinder for edge costs and by GlobeInterface to place path waypoints
  Vec3 GetTileSurfacePosition(uint32_t TileID) const {
    return GetDisplacedVertexPosition(TileID);
  }
  Vec3 GetTileSurfaceNormal(uint32_t TileID) const {
    return ComputeApproximateNormal(TileID);
  }

  const Vec3& GetCenter() const { return Center; }
  float GetRadius() const { return Radius; }
  // about how far apart neighbouring tiles' middles are
  float GetTileSpacing() const;

  void SetTransform(const Vec3& center, float radius) {
    Center = center;
    Radius = radius;
  }

  GlobeRayHit CastRay(const SimRay& LocalRay) const;

  // the drawn surface in Direction from the centre: where it stands and its
  // normal, from the elevation field the visual mesh samples between tiles
  // (BuildVisualMeshData), so it follows the ground as drawn rather than the
  // nearest tile, as CastRay does
  struct SurfaceSample {
    Vec3 Position;
    Vec3 Normal;
  };
  SurfaceSample SampleSurface(const Vec3& Direction) const;

 private:
  GeodesicMesh BuildSubdividedIcosahedron(
      unsigned int subdivisionFreq, const ProgressCallback& OnProgress) const;
  void BuildTilesFromMesh(const GeodesicMesh& mesh);
  void AssignElevationAndBiome(unsigned int seed);
  void AssignRichness();
  Vec3 GetDisplacedVertexPosition(uint32_t VertexIndex) const;
  std::vector<Tile> Tiles;
  Vec3 Center;
  float Radius;
  unsigned int ElevationSeed = 0;
  std::vector<DepositSpec> Deposits;
  // per deposit, then per tile
  std::vector<std::vector<uint8_t>> TileRichness;

  TileSpatialIndex SpatialIndex;

  void BuildTileSpatialIndex();
  uint32_t FindNearestTileFast(const Vec3& UnitDir) const;
  static std::pair<int, int> DirectionToBin(const Vec3& UnitDir,
                                            int LonBins, int LatBins);
  Vec3 ComputeApproximateNormal(uint32_t TileID) const;

  GeodesicMesh VisualMesh;
};
