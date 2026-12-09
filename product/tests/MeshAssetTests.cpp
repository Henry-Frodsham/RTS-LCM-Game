// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cmath>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <string>

#include "MeshAsset.h"
#include "RenderSystem.h"

// unit.gltf and city.gltf were converted from the Ogre .mesh files the game
// drew them with, so these are those files' numbers
TEST_CASE("MeshAsset - the unit loads as the box it was drawn as") {
  MeshData Unit;
  std::string Why;
  REQUIRE(LoadGltfMesh(MeshAssetPath("unit.gltf"), &Unit, &Why));

  CHECK(Unit.VertexCount() == 24);
  CHECK(Unit.Indices.size() == 36);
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

  CHECK(City.VertexCount() == 132);
  CHECK(City.Indices.size() == 180);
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

TEST_CASE("MeshAsset - Ogre's unit mesh is built from the glTF file, with "
         "its bounds") {
  RenderSystem& Rs = RenderSystem::GetInstance();
  Rs.Init();
  Ogre::Entity* Ent = Rs.CreateEntity("mesh_asset_unit", "unit.gltf");
  REQUIRE(Ent != nullptr);

  const Ogre::AxisAlignedBox& Bounds = Ent->getMesh()->getBounds();
  CHECK(Bounds.getMinimum().x == doctest::Approx(-0.0125f));
  CHECK(Bounds.getMaximum().y == doctest::Approx(0.1f));
  CHECK(Ent->getMesh()->getSubMesh(0)->indexData->indexCount == 36);

  // a second entity reuses the mesh rather than loading the file again
  CHECK(Rs.CreateEntity("mesh_asset_unit_2", "unit.gltf")->getMesh() ==
        Ent->getMesh());
  CHECK(Rs.CreateEntity("mesh_asset_missing", "no_such_mesh.gltf") ==
        nullptr);
}
