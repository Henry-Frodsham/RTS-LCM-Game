// Copyright (c) 2026 Henry Frodsham
#define CGLTF_IMPLEMENTATION
#include "engine/render/MeshAsset.h"

#include <cgltf.h>

#include <algorithm>
#include <cfloat>
#include <memory>
#include <string>
#include <utility>

std::filesystem::path MeshAssetPath(const std::filesystem::path& Folder,
                                    const std::string& MeshName) {
  return std::filesystem::current_path() / Folder / MeshName;
}

namespace {
const cgltf_accessor* FindAttribute(const cgltf_primitive& Primitive,
                                    cgltf_attribute_type Type) {
  for (cgltf_size i = 0; i < Primitive.attributes_count; ++i) {
    if (Primitive.attributes[i].type == Type &&
        Primitive.attributes[i].index == 0) {
      return Primitive.attributes[i].data;
    }
  }
  return nullptr;
}

bool Fail(std::string* Error, std::string Why) {
  if (Error != nullptr) {
    *Error = std::move(Why);
  }
  return false;
}
}  // namespace

bool LoadGltfMesh(const std::filesystem::path& Path, MeshData* Out,
                  std::string* Error) {
  const std::string File = Path.string();
  cgltf_options Options{};
  cgltf_data* Raw = nullptr;
  if (cgltf_parse_file(&Options, File.c_str(), &Raw) != cgltf_result_success) {
    return Fail(Error, File + " could not be read as glTF");
  }
  std::unique_ptr<cgltf_data, decltype(&cgltf_free)> Data(Raw, &cgltf_free);
  if (cgltf_load_buffers(&Options, Data.get(), File.c_str()) !=
      cgltf_result_success) {
    return Fail(Error, File + "'s buffers could not be loaded");
  }
  if (cgltf_validate(Data.get()) != cgltf_result_success) {
    return Fail(Error, File + " is not valid glTF");
  }
  if (Data->meshes_count == 0 || Data->meshes[0].primitives_count == 0) {
    return Fail(Error, File + " has no mesh");
  }

  const cgltf_primitive& Primitive = Data->meshes[0].primitives[0];
  if (Primitive.type != cgltf_primitive_type_triangles) {
    return Fail(Error, File + "'s mesh is not a triangle list");
  }
  const cgltf_accessor* Positions =
      FindAttribute(Primitive, cgltf_attribute_type_position);
  const cgltf_accessor* Normals =
      FindAttribute(Primitive, cgltf_attribute_type_normal);
  const cgltf_accessor* Uvs =
      FindAttribute(Primitive, cgltf_attribute_type_texcoord);
  if (Positions == nullptr || Normals == nullptr ||
      Positions->type != cgltf_type_vec3 || Normals->type != cgltf_type_vec3 ||
      Normals->count != Positions->count ||
      (Uvs != nullptr &&
       (Uvs->type != cgltf_type_vec2 || Uvs->count != Positions->count))) {
    return Fail(Error, File + "'s mesh needs a position and a normal for "
                              "every vertex");
  }

  const cgltf_size Count = Positions->count;
  MeshData Mesh;
  Mesh.Vertices.assign(Count * MeshData::kFloatsPerVertex, 0.f);
  Mesh.BoundsMin = Vec3(FLT_MAX, FLT_MAX, FLT_MAX);
  Mesh.BoundsMax = Vec3(-FLT_MAX, -FLT_MAX, -FLT_MAX);
  for (cgltf_size v = 0; v < Count; ++v) {
    float* Vertex = &Mesh.Vertices[v * MeshData::kFloatsPerVertex];
    cgltf_accessor_read_float(Positions, v, Vertex, 3);
    cgltf_accessor_read_float(Normals, v, Vertex + 3, 3);
    if (Uvs != nullptr) {
      cgltf_accessor_read_float(Uvs, v, Vertex + 6, 2);
    }
    Mesh.BoundsMin = Vec3(std::min(Mesh.BoundsMin.x, Vertex[0]),
                          std::min(Mesh.BoundsMin.y, Vertex[1]),
                          std::min(Mesh.BoundsMin.z, Vertex[2]));
    Mesh.BoundsMax = Vec3(std::max(Mesh.BoundsMax.x, Vertex[0]),
                          std::max(Mesh.BoundsMax.y, Vertex[1]),
                          std::max(Mesh.BoundsMax.z, Vertex[2]));
  }

  if (Primitive.material != nullptr &&
      Primitive.material->has_pbr_metallic_roughness) {
    Mesh.HasColour = true;
    std::copy_n(Primitive.material->pbr_metallic_roughness.base_color_factor,
                4, Mesh.Colour);
  }

  // a primitive without indices draws its vertices in order
  if (Primitive.indices != nullptr) {
    Mesh.Indices.resize(Primitive.indices->count);
    for (cgltf_size i = 0; i < Primitive.indices->count; ++i) {
      Mesh.Indices[i] = static_cast<uint32_t>(
          cgltf_accessor_read_index(Primitive.indices, i));
    }
  } else {
    Mesh.Indices.resize(Count);
    for (cgltf_size i = 0; i < Count; ++i) {
      Mesh.Indices[i] = static_cast<uint32_t>(i);
    }
  }
  if (Mesh.Indices.size() % 3 != 0 || Count == 0) {
    return Fail(Error, File + "'s mesh has no whole triangles");
  }
  for (uint32_t Index : Mesh.Indices) {
    if (Index >= Count) {
      return Fail(Error, File + "'s mesh indexes past its vertices");
    }
  }

  *Out = std::move(Mesh);
  return true;
}
