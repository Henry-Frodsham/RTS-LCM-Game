// Copyright (c) 2026 Henry Frodsham
#include "render/GlobeChunks.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

namespace {
constexpr int kCubeFaces = 6;
constexpr int kCells = kCubeFaces * kGlobeChunksAcross * kGlobeChunksAcross;

Vec3 VertexOf(const VisualMeshBufferData& Mesh, uint32_t Index) {
  const float* V = &Mesh.Positions[static_cast<std::size_t>(Index) * 3];
  return Vec3(V[0], V[1], V[2]);
}

float AngleBetween(const Vec3& UnitA, const Vec3& UnitB) {
  return std::acos(std::clamp(UnitA.Dot(UnitB), -1.f, 1.f));
}

// how far round from a point at Height a sphere of radius Lowest hides
float HorizonAngle(float Lowest, float Height) {
  return Height > Lowest ? std::acos(Lowest / Height) : 0.f;
}

// the square of the cube around the globe that Direction goes through
int CellOf(const Vec3& Direction) {
  const std::array<float, 3> D = {Direction.x, Direction.y, Direction.z};
  int Axis = 0;
  for (int i = 1; i < 3; ++i) {
    if (std::abs(D[i]) > std::abs(D[Axis])) Axis = i;
  }
  // by angle rather than distance across the face, for squares of like size
  const auto Along = [&](float Across) {
    constexpr float kFourOverPi = 1.2732395f;
    const float Place = std::atan(Across / std::abs(D[Axis])) * kFourOverPi;
    return std::clamp(
        static_cast<int>((Place + 1.f) * 0.5f * kGlobeChunksAcross), 0,
        kGlobeChunksAcross - 1);
  };
  const int Face = Axis * 2 + (D[Axis] < 0.f ? 1 : 0);
  const int Row = Along(D[(Axis + 1) % 3]);
  const int Column = Along(D[(Axis + 2) % 3]);
  return (Face * kGlobeChunksAcross + Row) * kGlobeChunksAcross + Column;
}

GlobeChunk MeasureChunk(const VisualMeshBufferData& Mesh, uint32_t First,
                        uint32_t Count, float Lowest) {
  GlobeChunk Chunk;
  Chunk.FirstIndex = First;
  Chunk.IndexCount = Count;
  constexpr float kFar = std::numeric_limits<float>::max();
  Vec3 Low(kFar, kFar, kFar), High(-kFar, -kFar, -kFar);
  for (uint32_t i = First; i < First + Count; ++i) {
    const Vec3 V = VertexOf(Mesh, Mesh.IndexData[i]);
    Low = Vec3(std::min(Low.x, V.x), std::min(Low.y, V.y),
               std::min(Low.z, V.z));
    High = Vec3(std::max(High.x, V.x), std::max(High.y, V.y),
                std::max(High.z, V.z));
  }
  Chunk.Middle = (Low + High) * 0.5f;
  Chunk.Direction = Chunk.Middle.Normalised();
  float Spread = 0.f, Highest = 0.f;
  for (uint32_t i = First; i < First + Count; ++i) {
    const Vec3 V = VertexOf(Mesh, Mesh.IndexData[i]);
    const float Height = V.Length();
    Chunk.Radius = std::max(Chunk.Radius, (V - Chunk.Middle).Length());
    Highest = std::max(Highest, Height);
    if (Height > 0.f) {
      Spread = std::max(Spread, AngleBetween(Chunk.Direction, V / Height));
    }
  }
  Chunk.Reach = Spread + HorizonAngle(Lowest, Highest);
  return Chunk;
}
}  // namespace

GlobeChunks SplitGlobe(VisualMeshBufferData* Mesh) {
  GlobeChunks Out;
  const std::size_t Triangles = Mesh->IndexData.size() / 3;
  if (Triangles == 0) return Out;

  // a counting sort of the triangles by cell
  std::vector<uint16_t> Cells(Triangles);
  std::array<uint32_t, kCells + 1> Starts = {};
  Out.Lowest = std::numeric_limits<float>::max();
  for (std::size_t T = 0; T < Triangles; ++T) {
    const uint32_t* Corner = &Mesh->IndexData[T * 3];
    const Vec3 Middle = (VertexOf(*Mesh, Corner[0]) +
                         VertexOf(*Mesh, Corner[1]) +
                         VertexOf(*Mesh, Corner[2])) /
                        3.f;
    // a flat triangle dips below its corners, by the most near its middle
    Out.Lowest = std::min(Out.Lowest, Middle.Length());
    const int Cell = CellOf(Middle);
    Cells[T] = static_cast<uint16_t>(Cell);
    ++Starts[Cell + 1];
  }
  constexpr float kSpare = 0.999f;  // the middle isn't quite the lowest point
  Out.Lowest *= kSpare;
  for (int Cell = 0; Cell < kCells; ++Cell) Starts[Cell + 1] += Starts[Cell];

  std::vector<uint32_t> Sorted(Triangles * 3);
  std::array<uint32_t, kCells + 1> Next = Starts;
  for (std::size_t T = 0; T < Triangles; ++T) {
    std::copy_n(&Mesh->IndexData[T * 3], 3, &Sorted[Next[Cells[T]]++ * 3]);
  }
  Mesh->IndexData = std::move(Sorted);

  for (int Cell = 0; Cell < kCells; ++Cell) {
    const uint32_t Count = Starts[Cell + 1] - Starts[Cell];
    if (Count == 0) continue;
    Out.Chunks.push_back(
        MeasureChunk(*Mesh, Starts[Cell] * 3, Count * 3, Out.Lowest));
  }
  return Out;
}

std::vector<IndexRange> VisibleGlobe(const GlobeChunks& Globe,
                                     const ViewFrustum& Frustum,
                                     const Vec3& Centre, const Vec3& Eye) {
  std::vector<IndexRange> Ranges;
  const Vec3 From = Eye - Centre;
  const float Height = From.Length();
  const Vec3 Up = Height > 0.f ? From / Height : Vec3::UnitY();
  const float EyeReach = HorizonAngle(Globe.Lowest, Height);
  // from inside the planet nothing is over a horizon
  const bool Outside = Height > Globe.Lowest;
  for (const GlobeChunk& Chunk : Globe.Chunks) {
    if (Outside &&
        AngleBetween(Up, Chunk.Direction) > EyeReach + Chunk.Reach) {
      continue;
    }
    if (!Frustum.Intersects(Centre + Chunk.Middle, Chunk.Radius)) continue;
    if (!Ranges.empty() &&
        Ranges.back().First + Ranges.back().Count == Chunk.FirstIndex) {
      Ranges.back().Count += Chunk.IndexCount;
    } else {
      Ranges.push_back({Chunk.FirstIndex, Chunk.IndexCount});
    }
  }
  return Ranges;
}
