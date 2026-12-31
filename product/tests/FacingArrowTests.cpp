// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <string>

#include "TestScene.h"
#include "engine/render/RenderSystem.h"
#include "render/RenderEvent.h"

// the facing arrow's whole job is to point somewhere and to keep looking like
// it points there from any camera angle. two earlier versions failed that by
// being flat: a flat shape has no thickness, so how much of it reaches the
// screen is decided by the angle it is seen from, and edge on there is
// nothing left of it at all.
//
// what can be checked without eyes on the screen is the geometry that
// property rests on - that the built arrow has real extent on all three axes,
// that it is longer than it is wide so it reads as pointing rather than as a
// blob, and that it is drawn in world space with a fixed orientation rather
// than anything that could be recomputed against a camera

namespace {
// the render side finds a unit's objects by entity, and its table outlives
// any one test's registry, so each arrow's unit gets an entity value no other
// test hands out
entt::entity NextArrowUnit() {
  static uint32_t Next = 50000;
  return static_cast<entt::entity>(Next++);
}

// builds one facing arrow through the render queue exactly as
// ECSHelper::CreateAndAddFacingArrowComponent does, and hands back the
// unit's render objects, or null
const UnitRenderObjects* BuildArrow(const std::string& Name, Vec3 Forward,
                                    Vec3 Up, entt::entity* OutUnit = nullptr) {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  // only this test's events should run when the queue is drained below
  RS.RenderQueue->Reset();

  // the unit and its mesh, made the way the world side asks for them
  const entt::entity Unit = NextArrowUnit();
  RS.RenderQueue->Enqueue(
      CreateSceneNodeEvent(Unit, Name + "_node", Vec3::Zero()));
  RS.RenderQueue->Enqueue(
      CreateUnitMeshEvent(Unit, Name + "_ent", "unit.gltf"));
  RS.RenderQueue->Enqueue(CreateFacingArrowEvent(Unit, 1, Forward, Up));
  RS.RenderQueue->Dispatch();
  if (OutUnit != nullptr) {
    *OutUnit = Unit;
  }

  // nothing is sent back - the render side keeps the arrow under the unit
  const UnitRenderObjects* Objects = TestScene().GetUnitRenderObjects(Unit);
  return Objects != nullptr && Objects->HasArrow ? Objects : nullptr;
}

// the box the arrow's triangles fill, in its own space
struct Box {
  Vec3 Min;
  Vec3 Max;
  Vec3 Size() const { return Max - Min; }
};

Box BoundsOf(const FacingArrowObject& Arrow) {
  Box B{Arrow.Triangles.front(), Arrow.Triangles.front()};
  for (const Vec3& P : Arrow.Triangles) {
    B.Min = Vec3(std::min(B.Min.x, P.x), std::min(B.Min.y, P.y),
                 std::min(B.Min.z, P.z));
    B.Max = Vec3(std::max(B.Max.x, P.x), std::max(B.Max.y, P.y),
                 std::max(B.Max.z, P.z));
  }
  return B;
}

// where the arrow's transform takes one of its own directions
Vec3 Turned(const UnitRenderObjects& Objects, const Vec3& Direction) {
  const Mat4 T = Objects.ArrowTransform();
  return (T.TransformPoint(Direction) - T.TransformPoint(Vec3::Zero()))
      .Normalised();
}

void CheckSame(const Vec3& A, const Vec3& B) {
  CHECK(A.x == doctest::Approx(B.x).epsilon(0.001));
  CHECK(A.y == doctest::Approx(B.y).epsilon(0.001));
  CHECK(A.z == doctest::Approx(B.z).epsilon(0.001));
}
}  // namespace

TEST_CASE("FacingArrow - the arrow is built with extent on all three axes, "
         "so it is a solid and not a flat shape") {
  const UnitRenderObjects* Built = BuildArrow(
      "arrow_solid", Vec3(0.f, 0.f, 1.f), Vec3(0.f, 1.f, 0.f));
  REQUIRE(Built != nullptr);
  REQUIRE_FALSE(Built->Arrow.Triangles.empty());
  CHECK_EQ(Built->Arrow.Triangles.size() % 3, 0);

  const Vec3 Size = BoundsOf(Built->Arrow).Size();

  // the y extent is the one that matters. it is the thickness the two earlier
  // flat versions did not have, and the reason this one still has a
  // silhouette when the camera drops towards the horizon
  CHECK(Size.y > 0.f);
  CHECK(Size.x > 0.f);
  CHECK(Size.z > 0.f);
}

TEST_CASE("FacingArrow - the arrow is longer along the direction it points "
         "than it is wide across it") {
  const UnitRenderObjects* Built = BuildArrow(
      "arrow_proportions", Vec3(0.f, 0.f, 1.f), Vec3(0.f, 1.f, 0.f));
  REQUIRE(Built != nullptr);

  const Vec3 Size = BoundsOf(Built->Arrow).Size();

  // local +Z is the facing direction (see ComputeFacingOrientation), so a
  // shape that is not clearly longest along z is not reading as an arrow
  CHECK(Size.z > Size.x);
  CHECK(Size.z > Size.y);
}

TEST_CASE("FacingArrow - the arrow starts at the unit and protrudes forwards "
         "rather than straddling it") {
  const UnitRenderObjects* Built = BuildArrow(
      "arrow_protrudes", Vec3(0.f, 0.f, 1.f), Vec3(0.f, 1.f, 0.f));
  REQUIRE(Built != nullptr);

  const Box Bounds = BoundsOf(Built->Arrow);

  // built from z == 0 at the unit out to z == Length ahead of it, so all of
  // it lies forward of the mount point
  CHECK(Bounds.Min.z == doctest::Approx(0.f));
  CHECK(Bounds.Max.z > 0.f);

  // and centred on the mount height, not hanging off one side of it
  CHECK(Bounds.Min.y == doctest::Approx(-Bounds.Max.y));

  // which is half way up the unit's mesh
  CHECK(Built->Arrow.Offset.y == doctest::Approx(Built->MeshTop * 0.5f));
  CHECK(Built->MeshTop == doctest::Approx(0.1f));
}

TEST_CASE("FacingArrow - the arrow holds its own world orientation rather "
         "than taking its unit's") {
  entt::entity Unit = entt::null;
  const UnitRenderObjects* Built = BuildArrow(
      "arrow_static", Vec3(0.f, 0.f, 1.f), Vec3(0.f, 1.f, 0.f), &Unit);
  REQUIRE(Built != nullptr);

  // the unit turned onto a sloping surface carries the arrow along with it,
  // but doesn't turn it: a taken orientation is exactly what would make the
  // arrow shift as the unit settles on the ground
  const Vec3 Before = Turned(*Built, Vec3::UnitZ());
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(RotateEntToSurfaceNormalEvent(
      Unit, Vec3(1.f, 1.f, 0.f).Normalised()));
  RS.RenderQueue->Dispatch();
  CheckSame(Turned(*Built, Vec3::UnitZ()), Before);

  // its mount point does go round with the unit
  const Vec3 Mount =
      Built->ArrowTransform().TransformPoint(Vec3::Zero()) - Built->Position;
  CheckSame(Mount.Normalised(), Vec3(1.f, 1.f, 0.f).Normalised());
}

TEST_CASE("FacingArrow - the arrow starts hidden, since nothing has selected "
         "the unit or attacked it yet, and is shown and hidden on request") {
  entt::entity Unit = entt::null;
  const UnitRenderObjects* Built = BuildArrow(
      "arrow_hidden", Vec3(0.f, 0.f, 1.f), Vec3(0.f, 1.f, 0.f), &Unit);
  REQUIRE(Built != nullptr);
  CHECK_FALSE(Built->Arrow.Visible);
  CHECK(Built->Arrow.OwnerId == 1.f);

  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(ChangeFacingArrowVisibilityEvent(Unit, true));
  RS.RenderQueue->Dispatch();
  CHECK(Built->Arrow.Visible);
}

TEST_CASE("FacingArrow - pointing the arrow a different way turns it and "
         "leaves the geometry alone") {
  const UnitRenderObjects* North = BuildArrow(
      "arrow_north", Vec3(0.f, 0.f, 1.f), Vec3(0.f, 1.f, 0.f));
  entt::entity EastUnit = entt::null;
  const UnitRenderObjects* East = BuildArrow(
      "arrow_east", Vec3(1.f, 0.f, 0.f), Vec3(0.f, 1.f, 0.f), &EastUnit);
  REQUIRE(North != nullptr);
  REQUIRE(East != nullptr);

  // the mesh is identical whichever way the unit faces - direction lives
  // entirely in the arrow's orientation, which is why UpdateFacingArrow-
  // OrientationEvent never has to touch geometry
  CHECK(North->Arrow.Triangles == East->Arrow.Triangles);
  CheckSame(Turned(*North, Vec3::UnitZ()), Vec3(0.f, 0.f, 1.f));
  CheckSame(Turned(*East, Vec3::UnitZ()), Vec3(1.f, 0.f, 0.f));

  // and turning it later does the same
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(UpdateFacingArrowOrientationEvent(
      EastUnit, Vec3(0.f, 0.f, -1.f), Vec3(0.f, 1.f, 0.f)));
  RS.RenderQueue->Dispatch();
  CheckSame(Turned(*East, Vec3::UnitZ()), Vec3(0.f, 0.f, -1.f));
  CHECK(East->Arrow.Triangles == North->Arrow.Triangles);
}

TEST_CASE("FacingArrow - the arrow turns local +Z onto the direction the "
         "unit is facing") {
  // the orientation is the entire direction mechanism: the geometry is built
  // once pointing along local +Z and never rebuilt, so if the orientation
  // does not map +Z onto Forward the arrow points somewhere the unit is not
  // going. this went wrong silently for a long time - a left handed axis
  // triple was handed to Quaternion::FromAxes, which expects a proper
  // rotation, and for a unit facing +Z it degenerated all the way to the
  // identity
  const Vec3 Up(0.f, 1.f, 0.f);

  struct Case {
    const char* Name;
    Vec3 Forward;
  };
  const Case Cases[] = {{"arrow_dir_pz", Vec3(0.f, 0.f, 1.f)},
                        {"arrow_dir_px", Vec3(1.f, 0.f, 0.f)},
                        {"arrow_dir_nz", Vec3(0.f, 0.f, -1.f)},
                        {"arrow_dir_nx", Vec3(-1.f, 0.f, 0.f)}};

  for (const Case& Current : Cases) {
    CAPTURE(Current.Name);
    const UnitRenderObjects* Built =
        BuildArrow(Current.Name, Current.Forward, Up);
    REQUIRE(Built != nullptr);
    CheckSame(Turned(*Built, Vec3::UnitZ()), Current.Forward);
  }
}

TEST_CASE("FacingArrow - the arrow keeps local +Y on the surface normal, so "
         "it lies along the ground rather than tilting off it") {
  const Vec3 Up(0.f, 1.f, 0.f);
  const UnitRenderObjects* Built =
      BuildArrow("arrow_upright", Vec3(1.f, 0.f, 0.f), Up);
  REQUIRE(Built != nullptr);
  CheckSame(Turned(*Built, Vec3::UnitY()), Up);
}

TEST_CASE("FacingArrow - a forward direction that is not already tangent to "
         "the surface is projected onto it rather than tilting the arrow") {
  const Vec3 Up(0.f, 1.f, 0.f);
  // a forward vector with a large component straight up the surface normal,
  // which is what a unit walking towards a steep tile hands over
  const UnitRenderObjects* Built =
      BuildArrow("arrow_tilted", Vec3(1.f, 4.f, 0.f), Up);
  REQUIRE(Built != nullptr);

  // the vertical part is thrown away, leaving the tangent direction
  CheckSame(Turned(*Built, Vec3::UnitZ()), Vec3(1.f, 0.f, 0.f));
}
