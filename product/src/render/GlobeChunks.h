// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <vector>

#include "engine/core/SimMath.h"
#include "engine/render/ViewFrustum.h"
#include "sim/Globe.h"

// the globe cut into patches, so a viewport draws only those it can see. the
// vertices stay shared between them, so there are no cracks: a chunk is a run
// of the index buffer. everything is relative to the globe's centre

// a patch is one square of a grid this many across, on each face of a cube
// around the globe
inline constexpr int kGlobeChunksAcross = 7;

struct GlobeChunk {
  uint32_t FirstIndex = 0;
  uint32_t IndexCount = 0;
  // a sphere holding it, for the frustum
  Vec3 Middle;
  float Radius = 0.f;
  // for the horizon: the way it lies, and how many radians further round than
  // the horizon that can be with its highest or nearest ground still in sight
  Vec3 Direction;
  float Reach = 0.f;
};

struct GlobeChunks {
  std::vector<GlobeChunk> Chunks;
  // no ground is nearer the centre than this, so it hides what is behind it
  float Lowest = 0.f;
};

struct IndexRange {
  uint32_t First = 0;
  uint32_t Count = 0;
};

// cuts Mesh into chunks, putting its triangles in chunk order
GlobeChunks SplitGlobe(VisualMeshBufferData* Mesh);

// what to draw for a camera at Eye seeing Frustum. chunks side by side in the
// index buffer come as one range. a chunk out of sight may be drawn, but one
// in sight is never left out
std::vector<IndexRange> VisibleGlobe(const GlobeChunks& Globe,
                                     const ViewFrustum& Frustum,
                                     const Vec3& Centre, const Vec3& Eye);
