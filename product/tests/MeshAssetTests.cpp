// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cmath>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <string>

#include "render/MeshAsset.h"
#include "render/RenderSystem.h"

// unit.gltf and city.gltf were converted from the Ogre .mesh files the game
// drew them with, so these are those files' numbers
TEST_CASE("MeshAsset - the unit loads as the box it was drawn as") {
  MeshData Unit;
  std::string Why;
  REQUIRE(LoadGltfMesh(MeshAssetPath("unit.gltf"), &Unit, &Why));

  CHECK_EQ(Unit.VertexCount(), 24);
  CHECK_EQ(Unit.Indices.size(), 36);
  CHECK(Unit.BoundsMin.x == doctest::Approx(-0.0125f));
  CHECK(Unit.BoundsMin.y == doctest::Approx(0.f));
  CHECK(Unit.BoundsMin.z == doctest::Approx(-0.0125f));
  CHECK(Unit.BoundsMax.x == doctest::Approx(0.0125f));
  CHECK(Unit.BoundsMax.y == doctest::Approx(0.1f));
  CHECK(Unit.BoundsMax.z == doctest::Approx(0.0125f));

  for (size_t v = 0; v < Unit.VertexCount(); ++v) {
    const float* N = &Unit.Vertices[v * MeshData::kFloatsPerVertex + 3];
    CHECK(std::sqrt(N[0] * N[0] + N[1] * N[1] + N[2] * N[2]) ==
          doctest::Approx(1.f));
  }
}

TEST_CASE("MeshAsset - the city loads, standing on its base") {
  MeshData City;
  std::string Why;
  REQUIRE(LoadGltfMesh(MeshAssetPath("city.gltf"), &City, &Why));

  CHECK_EQ(City.VertexCount(), 132);
  CHECK_EQ(City.Indices.size(), 180);
  CHECK(City.BoundsMin.y == doctest::Approx(0.f));
  CHECK(City.BoundsMax.x == doctest::Approx(0.0225f));
  CHECK(City.BoundsMax.y == doctest::Approx(0.027f));
}

TEST_CASE("MeshAsset - a missing or broken file fails and says which") {
  MeshData Mesh;
  std::string Why;
  CHECK_FALSE(LoadGltfMesh(MeshAssetPath("no_such_mesh.gltf"), &Mesh, &Why));
  CHECK(Why.find("no_such_mesh.gltf") != std::string::npos);

  const std::filesystem::path Broken =
      std::filesystem::temp_directory_path() / "mesh_asset_broken.gltf";
  { std::ofstream(Broken) << "{ \"asset\": { \"version\": \"2.0\" } }"; }
  Why.clear();
  CHECK_FALSE(LoadGltfMesh(Broken, &Mesh, &Why));
  CHECK(Why.find("no mesh") != std::string::npos);
  std::filesystem::remove(Broken);
}

TEST_CASE("MeshAsset - the renderer loads the unit mesh from its glTF "
         "file once, with its bounds") {
  RenderSystem& Rs = RenderSystem::GetInstance();
  Rs.Init();
  REQUIRE(Rs.EnsureMeshLoaded("unit.gltf"));
  const LoadedMesh* Mesh = Rs.FindMesh("unit.gltf");
  REQUIRE(Mesh != nullptr);

  CHECK(Mesh->BoundsMin.x == doctest::Approx(-0.0125f));
  CHECK(Mesh->BoundsMax.y == doctest::Approx(0.1f));

  // asked again, it is the mesh already loaded rather than the file again
  CHECK(Rs.EnsureMeshLoaded("unit.gltf"));
  CHECK(Rs.FindMesh("unit.gltf") == Mesh);
  CHECK_FALSE(Rs.EnsureMeshLoaded("no_such_mesh.gltf"));
  CHECK(Rs.FindMesh("no_such_mesh.gltf") == nullptr);
}
