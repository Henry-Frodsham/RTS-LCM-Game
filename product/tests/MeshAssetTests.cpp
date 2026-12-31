// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cmath>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <string>

#include "engine/render/MeshAsset.h"
#include "render/WorldScene.h"
#include "engine/render/RenderSystem.h"

// unit.gltf was converted from the Ogre .mesh file the game drew it with, so
// these are that file's numbers. house.gltf is the same box, squashed
TEST_CASE("MeshAsset - the unit loads as the box it was drawn as") {
  MeshData Unit;
  std::string Why;
  REQUIRE(LoadGltfMesh(MeshAssetPath(kMeshFolder, "unit.gltf"), &Unit, &Why));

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

TEST_CASE("MeshAsset - a house loads as a small box standing on its base") {
  MeshData House;
  std::string Why;
  REQUIRE(LoadGltfMesh(MeshAssetPath(kMeshFolder, "house.gltf"), &House, &Why));

  CHECK_EQ(House.VertexCount(), 24);
  CHECK_EQ(House.Indices.size(), 36);
  CHECK(House.BoundsMin.x == doctest::Approx(-0.003f));
  CHECK(House.BoundsMin.y == doctest::Approx(0.f));
  CHECK(House.BoundsMax.x == doctest::Approx(0.003f));
  CHECK(House.BoundsMax.y == doctest::Approx(0.006f));
}

TEST_CASE("MeshAsset - a missing or broken file fails and says which") {
  MeshData Mesh;
  std::string Why;
  CHECK_FALSE(LoadGltfMesh(MeshAssetPath(kMeshFolder, "no_such_mesh.gltf"),
                           &Mesh, &Why));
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

TEST_CASE("MeshAsset - the caravan is a small brown box, smaller than a "
          "unit, and a mesh with no material has no colour") {
  MeshData Caravan;
  std::string Why;
  REQUIRE(LoadGltfMesh(MeshAssetPath(kMeshFolder, "caravan.gltf"),
                       &Caravan, &Why));
  CHECK_EQ(Caravan.VertexCount(), 24);
  CHECK(Caravan.HasColour);
  CHECK_GT(Caravan.Colour[0], Caravan.Colour[2]);
  CHECK_GT(Caravan.Colour[1], Caravan.Colour[2]);
  // a rectangle: longer than wide, and lower than a unit
  CHECK_GT(Caravan.BoundsMax.z - Caravan.BoundsMin.z,
           Caravan.BoundsMax.x - Caravan.BoundsMin.x);
  MeshData Unit;
  REQUIRE(LoadGltfMesh(MeshAssetPath(kMeshFolder, "unit.gltf"), &Unit, &Why));
  CHECK_FALSE(Unit.HasColour);
  CHECK_LT(Caravan.BoundsMax.y, Unit.BoundsMax.y);
}

TEST_CASE("MeshAssetPath - is in the folder it is given") {
  CHECK(MeshAssetPath("some/meshes", "box.gltf") ==
        std::filesystem::current_path() / "some" / "meshes" / "box.gltf");
}
