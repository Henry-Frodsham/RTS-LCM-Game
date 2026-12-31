// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <filesystem>  // NOLINT(build/c++17)
#include <string>
#include <vector>

#include "engine/core/SimMath.h"

// a mesh as plain data, read from a glTF file. no renderer types: whichever
// renderer draws it uploads Vertices and Indices as they are
struct MeshData {
  // interleaved, kFloatsPerVertex to a vertex: position xyz, normal xyz,
  // texture coordinate uv
  static constexpr int kFloatsPerVertex = 8;
  std::vector<float> Vertices;
  // three to a triangle
  std::vector<uint32_t> Indices;

  // the box the positions fill
  Vec3 BoundsMin;
  Vec3 BoundsMax;

  // the material's base colour, if the file gives one
  bool HasColour = false;
  float Colour[4] = {1.f, 1.f, 1.f, 1.f};

  size_t VertexCount() const { return Vertices.size() / kFloatsPerVertex; }
};

// where a mesh in Folder is. Folder is relative to the working directory,
// which is the exe's folder (the build copies resources there)
std::filesystem::path MeshAssetPath(const std::filesystem::path& Folder,
                                    const std::string& MeshName);

// reads the first mesh's first primitive from a .gltf or .glb file: a
// triangle list with POSITION and NORMAL, TEXCOORD_0 if it has one (zero
// otherwise) and its material's base colour if it has one. false, with a
// reason in Error, for anything else or a file that can't be read
bool LoadGltfMesh(const std::filesystem::path& Path, MeshData* Out,
                  std::string* Error);
