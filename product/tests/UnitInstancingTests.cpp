// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cmath>
#include <string>
#include <unordered_map>

#include <entt/entt.hpp>

#include "engine/render/OrbitCamera.h"
#include "engine/render/RenderSystem.h"
#include "engine/render/ViewFrustum.h"
#include "render/SceneColours.h"
#include "render/WorldScene.h"

// units are drawn one instanced draw per mesh per view, and only those whose
// bounding sphere is in the view's frustum (WorldScene::Draw).
// these build the frustum and the batches from tables of the tests' own, so
// no units left by other tests in the renderer's table get in

namespace {
// a camera at (0, 0, 10) looking down -z at the origin
OrbitCamera LookingAtOrigin() {
  OrbitCamera Camera;
  Camera.SetClipDistances(1.f, 100.f);
  Camera.SetDistanceLimits(1.f, 50.f);
  Camera.Init(Vec3::Zero(), 10.f);
  return Camera;
}

ViewFrustum FrustumOf(const OrbitCamera& Camera) {
  return ViewFrustum::FromViewProjection(Camera.ViewProjection(1.5f));
}

// a unit-sized box, as unit.gltf is near enough
LoadedMesh Box(float Half) {
  LoadedMesh Mesh;
  Mesh.BoundsMin = Vec3(-Half, -Half, -Half);
  Mesh.BoundsMax = Vec3(Half, Half, Half);
  return Mesh;
}

UnitRenderObjects UnitAt(const Vec3& Position, const std::string& Mesh,
                         float Owner = 1.f) {
  UnitRenderObjects Objects;
  Objects.MeshName = Mesh;
  Objects.Position = Position;
  Objects.OwnerId = Owner;
  return Objects;
}

entt::entity Id(uint32_t Value) { return static_cast<entt::entity>(Value); }

size_t CountOf(const UnitInstanceBatches& Batches, const std::string& Mesh) {
  auto Found = Batches.find(Mesh);
  return Found == Batches.end() ? 0 : Found->second.size();
}
}  // namespace

TEST_CASE("ViewFrustum - holds what the camera looks at, and nothing behind "
          "it, past its far plane or off to the side") {
  const ViewFrustum Frustum = FrustumOf(LookingAtOrigin());

  for (const SimPlane& Plane : Frustum.Planes) {
    CHECK_EQ(Plane.Normal.Length(), doctest::Approx(1.f));
  }
  CHECK(Frustum.Intersects(Vec3::Zero(), 0.f));
  // behind the camera, and nearer than its near plane
  CHECK_FALSE(Frustum.Intersects(Vec3(0.f, 0.f, 20.f), 1.f));
  CHECK_FALSE(Frustum.Intersects(Vec3(0.f, 0.f, 9.5f), 0.1f));
  // past the far plane, 100 from the camera
  CHECK_FALSE(Frustum.Intersects(Vec3(0.f, 0.f, -95.f), 1.f));
  CHECK(Frustum.Intersects(Vec3(0.f, 0.f, -85.f), 1.f));
  // 45 degrees of view up and down: at 10 away the view is about 4.1 high
  CHECK_FALSE(Frustum.Intersects(Vec3(0.f, 10.f, 0.f), 1.f));
  CHECK_FALSE(Frustum.Intersects(Vec3(20.f, 0.f, 0.f), 1.f));
}

TEST_CASE("ViewFrustum - a sphere just over an edge is kept, one just clear "
          "of it is not") {
  const ViewFrustum Frustum = FrustumOf(LookingAtOrigin());
  // the top plane at the origin's depth: tan(22.5 degrees) * 10
  const float Edge = 4.1421356f;
  // the plane leans away, so a sphere's reach towards it is its radius over
  // the cosine of half the field of view
  const float Reach = 1.f / std::cos(OrbitCamera::kFieldOfViewY / 2.f);
  CHECK(Frustum.Intersects(Vec3(0.f, Edge + Reach * 0.9f, 0.f), 1.f));
  CHECK_FALSE(Frustum.Intersects(Vec3(0.f, Edge + Reach * 1.1f, 0.f), 1.f));
}

TEST_CASE("HouseTransform - a quarter of a house is under the ground, along "
          "the ground's own up") {
  const float Height = 0.006f;
  for (const Vec3& Up : {Vec3::UnitY(), Vec3(1.f, 2.f, -2.f).Normalised()}) {
    const GroundPoint Ground{Vec3(0.3f, -0.1f, 2.f), Up};
    const Mat4 Transform = HouseTransform(Ground, Height);
    const Vec3 Base = Transform.TransformPoint(Vec3::Zero());
    const Vec3 Roof = Transform.TransformPoint(Vec3(0.f, Height, 0.f));
    CHECK_EQ((Base - Ground.Position).Dot(Up) / Height,
             doctest::Approx(-0.25f).epsilon(0.001));
    CHECK_EQ((Roof - Ground.Position).Dot(Up) / Height,
             doctest::Approx(0.75f).epsilon(0.001));
    CHECK_EQ((Roof - Base).Length() / Height,
             doctest::Approx(1.f).epsilon(0.001));
  }
}

TEST_CASE("HouseTransform - a mesh with no height stands on the ground") {
  const GroundPoint Ground{Vec3(1.f, 2.f, 3.f), Vec3::UnitY()};
  const Vec3 Base = HouseTransform(Ground, 0.f).TransformPoint(Vec3::Zero());
  CHECK_EQ((Base - Ground.Position).Length(), doctest::Approx(0.f));
}

TEST_CASE("CollectUnitInstances - one batch per mesh, of the units in view "
          "only") {
  const std::unordered_map<std::string, LoadedMesh> Meshes = {
      {"unit.gltf", Box(0.05f)}, {"city.gltf", Box(0.1f)}};
  std::unordered_map<entt::entity, UnitRenderObjects> Units = {
      {Id(1), UnitAt(Vec3(0.f, 0.f, 0.f), "unit.gltf")},
      {Id(2), UnitAt(Vec3(1.f, 0.f, 0.f), "unit.gltf")},
      {Id(3), UnitAt(Vec3(0.f, 1.f, 0.f), "city.gltf")},
      // behind the camera
      {Id(4), UnitAt(Vec3(0.f, 0.f, 30.f), "unit.gltf")},
      // no mesh yet, and a mesh that was never loaded
      {Id(5), UnitAt(Vec3::Zero(), "")},
      {Id(6), UnitAt(Vec3::Zero(), "missing.gltf")}};

  UnitInstanceBatches Batches;
  CollectUnitInstances(Units, Meshes, FrustumOf(LookingAtOrigin()), &Batches);

  CHECK_EQ(CountOf(Batches, "unit.gltf"), 2u);
  CHECK_EQ(CountOf(Batches, "city.gltf"), 1u);
  CHECK_EQ(CountOf(Batches, "missing.gltf"), 0u);
  CHECK_EQ(CountOf(Batches, ""), 0u);
}

TEST_CASE("CollectUnitInstances - an instance carries the unit's transform "
          "column by column, its owned colour and its owner") {
  const std::unordered_map<std::string, LoadedMesh> Meshes = {
      {"unit.gltf", Box(0.05f)}};
  UnitRenderObjects Selected = UnitAt(Vec3(0.5f, -0.5f, 1.f), "unit.gltf", 3.f);
  Selected.Orientation = Quat::FromAngleAxis(0.7f, Vec3::UnitY());
  Selected.Scale = 2.f;
  Selected.Material = "RED_UNIT";
  const std::unordered_map<entt::entity, UnitRenderObjects> Units = {
      {Id(1), Selected}};

  UnitInstanceBatches Batches;
  CollectUnitInstances(Units, Meshes, FrustumOf(LookingAtOrigin()), &Batches);
  REQUIRE(CountOf(Batches, "unit.gltf") == 1);
  const UnitInstance& Instance = Batches["unit.gltf"][0];

  const Mat4 Transform = Selected.Transform();
  for (int Row = 0; Row < 4; ++Row) {
    for (int Col = 0; Col < 4; ++Col) {
      CAPTURE(Row);
      CAPTURE(Col);
      CHECK_EQ(Instance.Model[Col * 4 + Row], Transform.M[Row][Col]);
    }
  }
  const Rgba Red = SceneColours::OwnedUnitColour("RED_UNIT");
  CHECK_EQ(Instance.ColourAndOwner[0], Red.R);
  CHECK_EQ(Instance.ColourAndOwner[1], Red.G);
  CHECK_EQ(Instance.ColourAndOwner[2], Red.B);
  CHECK_EQ(Instance.ColourAndOwner[3], 3.f);
}

TEST_CASE("CollectUnitInstances - the sphere grows with the unit's scale, so "
          "a large unit just off screen is still drawn") {
  const std::unordered_map<std::string, LoadedMesh> Meshes = {
      {"unit.gltf", Box(0.5f)}};
  // the right edge at the origin's depth is about 6.2 across; the box's
  // sphere has a radius of about 0.87, or 8.7 scaled by 10
  UnitRenderObjects Small = UnitAt(Vec3(9.f, 0.f, 0.f), "unit.gltf");
  UnitRenderObjects Large = Small;
  Large.Scale = 10.f;

  UnitInstanceBatches Batches;
  CollectUnitInstances({{Id(1), Small}}, Meshes, FrustumOf(LookingAtOrigin()),
                       &Batches);
  CHECK_EQ(CountOf(Batches, "unit.gltf"), 0u);
  CollectUnitInstances({{Id(1), Large}}, Meshes, FrustumOf(LookingAtOrigin()),
                       &Batches);
  CHECK_EQ(CountOf(Batches, "unit.gltf"), 1u);
}

TEST_CASE("CollectUnitInstances - a second frame starts from empty batches, "
          "so units that left the view or died aren't drawn again") {
  const std::unordered_map<std::string, LoadedMesh> Meshes = {
      {"unit.gltf", Box(0.05f)}};
  std::unordered_map<entt::entity, UnitRenderObjects> Units = {
      {Id(1), UnitAt(Vec3::Zero(), "unit.gltf")},
      {Id(2), UnitAt(Vec3(1.f, 0.f, 0.f), "unit.gltf")}};
  UnitInstanceBatches Batches;
  CollectUnitInstances(Units, Meshes, FrustumOf(LookingAtOrigin()), &Batches);
  REQUIRE(CountOf(Batches, "unit.gltf") == 2);

  Units.erase(Id(2));
  Units[Id(1)].Position = Vec3(0.f, 0.f, 50.f);
  CollectUnitInstances(Units, Meshes, FrustumOf(LookingAtOrigin()), &Batches);
  CHECK_EQ(CountOf(Batches, "unit.gltf"), 0u);
}

TEST_CASE("RenderSystem - the tests' window is hidden, so it never takes "
          "focus from what the user has open") {
  RenderSystem::GetInstance().Init();
  SDL_Window* Window = RenderSystem::GetInstance().GetSDLWindow();
  REQUIRE(Window != nullptr);
  CHECK_NE((SDL_GetWindowFlags(Window) & SDL_WINDOW_HIDDEN), 0u);
  CHECK_EQ((SDL_GetWindowFlags(Window) & SDL_WINDOW_FULLSCREEN), 0u);
}

TEST_CASE("CollectUnitInstances - a hidden unit is not drawn, and a mesh's "
          "own colour is its owner's until it is selected") {
  LoadedMesh Brown = Box(0.05f);
  Brown.Tint = Rgba{0.4f, 0.26f, 0.12f, 1.f};
  const std::unordered_map<std::string, LoadedMesh> Meshes = {
      {"caravan.gltf", Brown}};
  UnitRenderObjects Hidden = UnitAt(Vec3::Zero(), "caravan.gltf");
  Hidden.Hidden = true;
  UnitRenderObjects Shown = UnitAt(Vec3(0.f, 0.5f, 0.f), "caravan.gltf");
  std::unordered_map<entt::entity, UnitRenderObjects> Units = {
      {Id(1), Hidden}, {Id(2), Shown}};

  UnitInstanceBatches Batches;
  CollectUnitInstances(Units, Meshes, FrustumOf(LookingAtOrigin()), &Batches);
  REQUIRE_EQ(CountOf(Batches, "caravan.gltf"), 1u);
  CHECK_EQ(Batches["caravan.gltf"][0].ColourAndOwner[0], 0.4f);
  CHECK_EQ(Batches["caravan.gltf"][0].ColourAndOwner[2], 0.12f);

  Units.at(Id(2)).Material = "RED_UNIT";
  Units.at(Id(1)).Hidden = false;
  CollectUnitInstances(Units, Meshes, FrustumOf(LookingAtOrigin()), &Batches);
  CHECK_EQ(CountOf(Batches, "caravan.gltf"), 2u);
  CHECK_EQ(Batches["caravan.gltf"][0].ColourAndOwner[1] +
               Batches["caravan.gltf"][1].ColourAndOwner[1],
           doctest::Approx(0.26f));
}
