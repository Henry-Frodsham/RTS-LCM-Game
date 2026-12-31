// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <entt/entt.hpp>
#include <cmath>   // NOLINT(build/include_order)
#include <vector>  // NOLINT(build/include_order)

#include "sim/CommonGameObjectComponents.h"
#include "engine/core/SimMath.h"
#include "sim/TransformComponent.h"
#include "sim/UnitPicking.h"

// what a click can land on is the simulation's to decide now: an upright
// cylinder per selectable entity, tested against the cursor's ray. these
// cover the cylinder test itself and the choice between several entities

// --------------------------------------------------- the cylinder itself

namespace {
// a cylinder standing on the origin, up +Y, 1 wide each way and 2 tall
constexpr float kRadius = 1.f;
constexpr float kHeight = 2.f;

bool Hits(const SimRay& Ray, float* Distance) {
  return IntersectRayUprightCylinder(Ray, Vec3::Zero(), Vec3::UnitY(),
                                     kRadius, kHeight, Distance);
}
}  // namespace

TEST_CASE("Pick cylinder - a ray from the side meets the side") {
  float Distance = 0.f;
  REQUIRE(Hits(SimRay(Vec3(-5.f, 1.f, 0.f), Vec3::UnitX()), &Distance));
  CHECK(Distance == doctest::Approx(4.f));
}

TEST_CASE("Pick cylinder - a ray from straight above meets the top") {
  float Distance = 0.f;
  REQUIRE(Hits(SimRay(Vec3(0.5f, 10.f, 0.f), -Vec3::UnitY()), &Distance));
  CHECK(Distance == doctest::Approx(8.f));
}

TEST_CASE("Pick cylinder - a ray from straight below meets the base") {
  float Distance = 0.f;
  REQUIRE(Hits(SimRay(Vec3(0.f, -3.f, 0.5f), Vec3::UnitY()), &Distance));
  CHECK(Distance == doctest::Approx(3.f));
}

TEST_CASE("Pick cylinder - a slanted ray through the top edge meets the "
         "top, not the side further on") {
  // down at 45 degrees towards the top rim: it crosses the top plane inside
  // the rim before it could reach the side
  const SimRay Ray(Vec3(-3.f, 5.f, 0.f), Vec3(1.f, -1.f, 0.f).Normalised());
  float Distance = 0.f;
  REQUIRE(Hits(Ray, &Distance));
  CHECK(Ray.PointAt(Distance).y == doctest::Approx(kHeight));
  CHECK(Ray.PointAt(Distance).x == doctest::Approx(0.f));
}

TEST_CASE("Pick cylinder - rays that pass above, beside or below miss") {
  float Distance = 0.f;
  CHECK_FALSE(Hits(SimRay(Vec3(-5.f, 2.5f, 0.f), Vec3::UnitX()), &Distance));
  CHECK_FALSE(Hits(SimRay(Vec3(-5.f, 1.f, 1.5f), Vec3::UnitX()), &Distance));
  CHECK_FALSE(Hits(SimRay(Vec3(-5.f, -0.5f, 0.f), Vec3::UnitX()), &Distance));
  CHECK_FALSE(Hits(SimRay(Vec3(1.5f, 10.f, 0.f), -Vec3::UnitY()), &Distance));
}

TEST_CASE("Pick cylinder - nothing behind the ray's origin counts") {
  float Distance = 0.f;
  CHECK_FALSE(Hits(SimRay(Vec3(5.f, 1.f, 0.f), Vec3::UnitX()), &Distance));
}

TEST_CASE("Pick cylinder - a ray starting inside meets it where it leaves") {
  float Distance = 0.f;
  REQUIRE(Hits(SimRay(Vec3(0.f, 1.f, 0.f), Vec3::UnitX()), &Distance));
  CHECK(Distance == doctest::Approx(1.f));
}

TEST_CASE("Pick cylinder - stands along whatever up it is given") {
  // on the +X side of a globe, so up is +X and the cylinder lies along it
  const Vec3 Base(10.f, 0.f, 0.f);
  float Distance = 0.f;
  // from above in the cylinder's own sense, which is from +X
  REQUIRE(IntersectRayUprightCylinder(SimRay(Vec3(20.f, 0.f, 0.f),
                                             -Vec3::UnitX()),
                                      Base, Vec3::UnitX(), kRadius, kHeight,
                                      &Distance));
  CHECK(Distance == doctest::Approx(8.f));
  // across it at half height, from -Y
  REQUIRE(IntersectRayUprightCylinder(SimRay(Vec3(11.f, -5.f, 0.f),
                                             Vec3::UnitY()),
                                      Base, Vec3::UnitX(), kRadius, kHeight,
                                      &Distance));
  CHECK(Distance == doctest::Approx(4.f));
  // above its top, which world +Y would have counted as beside it
  CHECK_FALSE(IntersectRayUprightCylinder(SimRay(Vec3(13.f, -5.f, 0.f),
                                                 Vec3::UnitY()),
                                          Base, Vec3::UnitX(), kRadius,
                                          kHeight, &Distance));
}

// ------------------------------------------------- choosing an entity

namespace {
entt::entity PlaceSelectable(entt::registry* Registry, const Vec3& Position) {
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Position, Vec3::UnitY());
  Registry->emplace<SelectableComponent>(Entity, 0.5f, 1.f);
  return Entity;
}

// along +X at half the height of the cylinders above
const SimRay kAlongX(Vec3(-10.f, 0.5f, 0.f), Vec3::UnitX());
constexpr float kFarAway = 1000.f;
}  // namespace

TEST_CASE("PickSelectable - the nearest along the ray wins") {
  entt::registry Registry;
  const entt::entity Far = PlaceSelectable(&Registry, Vec3(5.f, 0.f, 0.f));
  const entt::entity Near = PlaceSelectable(&Registry, Vec3(0.f, 0.f, 0.f));
  (void)Far;

  const SelectablePick Pick = PickSelectable(Registry, kAlongX, kFarAway);
  REQUIRE(Pick.HasEntity());
  CHECK(Pick.Entity == Near);
  CHECK(Pick.Distance == doctest::Approx(9.5f));
}

TEST_CASE("PickSelectable - nothing at or past the reach is picked") {
  // the reach is where the ray meets the ground, so this is a unit on the
  // other side of the globe
  entt::registry Registry;
  PlaceSelectable(&Registry, Vec3(0.f, 0.f, 0.f));

  CHECK_FALSE(PickSelectable(Registry, kAlongX, 9.5f).HasEntity());
  CHECK(PickSelectable(Registry, kAlongX, 9.6f).HasEntity());
}

TEST_CASE("PickSelectable - only entities with a pick shape and a position "
         "count") {
  entt::registry Registry;
  const entt::entity NoShape = Registry.create();
  Registry.emplace<TransformComponent>(NoShape, Vec3::Zero(), Vec3::UnitY());
  const entt::entity NoPosition = Registry.create();
  Registry.emplace<SelectableComponent>(NoPosition, 0.5f, 1.f);

  CHECK_FALSE(PickSelectable(Registry, kAlongX, kFarAway).HasEntity());
}

TEST_CASE("PickSelectable - two entities in the same place go to the lower "
         "entity, whatever order the registry holds them in") {
  entt::registry Registry;
  const entt::entity First = PlaceSelectable(&Registry, Vec3::Zero());
  const entt::entity Second = PlaceSelectable(&Registry, Vec3::Zero());
  // reverse the storage order, so the view meets Second first
  Registry.sort<SelectableComponent>(
      [](entt::entity A, entt::entity B) { return A > B; });

  const SelectablePick Pick = PickSelectable(Registry, kAlongX, kFarAway);
  REQUIRE(Pick.HasEntity());
  CHECK(Pick.Entity == (First < Second ? First : Second));
}

// ------------------------------------------------- the box drag's test

namespace {
// a volume nothing is outside of, with one plane swapped in to test against
ScreenBoxVolume OnlyPlane(const SimPlane& Plane) {
  ScreenBoxVolume Volume;
  for (SimPlane& Each : Volume.Planes) {
    Each = SimPlane(Vec3::UnitY(), 1000.f);
  }
  Volume.Planes[2] = Plane;
  return Volume;
}

// the same cylinder as above: on the origin, up +Y, radius 1, height 2
bool Touches(const SimPlane& Plane) {
  return UprightCylinderTouchesVolume(OnlyPlane(Plane), Vec3::Zero(),
                                      Vec3::UnitY(), kRadius, kHeight);
}
}  // namespace

TEST_CASE("Box cylinder - wholly in front of a plane is inside, wholly "
         "behind it is out") {
  CHECK(Touches(SimPlane::Through(Vec3(-3.f, 0.f, 0.f), Vec3::UnitX())));
  CHECK_FALSE(Touches(SimPlane::Through(Vec3(3.f, 0.f, 0.f), Vec3::UnitX())));
}

TEST_CASE("Box cylinder - a plane through the cylinder's side keeps it, "
         "one just past its rim doesn't") {
  // the centre is behind both, but the rim reaches x = 1
  CHECK(Touches(SimPlane::Through(Vec3(0.99f, 0.f, 0.f), Vec3::UnitX())));
  CHECK_FALSE(
      Touches(SimPlane::Through(Vec3(1.01f, 0.f, 0.f), Vec3::UnitX())));
}

TEST_CASE("Box cylinder - its height counts, not just where it stands") {
  // the base is below these planes, the top (y = 2) above the first only
  CHECK(Touches(SimPlane::Through(Vec3(0.f, 1.9f, 0.f), Vec3::UnitY())));
  CHECK_FALSE(
      Touches(SimPlane::Through(Vec3(0.f, 2.1f, 0.f), Vec3::UnitY())));
  // and facing down, the base is what reaches
  CHECK(Touches(SimPlane::Through(Vec3(0.f, 0.1f, 0.f), -Vec3::UnitY())));
  CHECK_FALSE(
      Touches(SimPlane::Through(Vec3(0.f, -0.1f, 0.f), -Vec3::UnitY())));
}

TEST_CASE("Box cylinder - at a slant, the corner of the rim nearest the "
         "plane is what counts") {
  // facing (1, 1, 0) / sqrt 2: the furthest point is the top rim at
  // (1, 2, 0), sqrt(2) * 1.5 along the normal from the origin
  const Vec3 Normal = Vec3(1.f, 1.f, 0.f).Normalised();
  const float Reach = 3.f / std::sqrt(2.f);
  CHECK(Touches(SimPlane(Normal, -(Reach - 0.01f))));
  CHECK_FALSE(Touches(SimPlane(Normal, -(Reach + 0.01f))));
}

TEST_CASE("Box cylinder - out of any one plane is out of the volume") {
  ScreenBoxVolume Volume =
      OnlyPlane(SimPlane::Through(Vec3(-3.f, 0.f, 0.f), Vec3::UnitX()));
  REQUIRE(UprightCylinderTouchesVolume(Volume, Vec3::Zero(), Vec3::UnitY(),
                                       kRadius, kHeight));
  Volume.Planes[4] = SimPlane::Through(Vec3(0.f, 0.f, 5.f), Vec3::UnitZ());
  CHECK_FALSE(UprightCylinderTouchesVolume(Volume, Vec3::Zero(),
                                           Vec3::UnitY(), kRadius, kHeight));
}

TEST_CASE("Box select - every selectable inside, in entity order whatever "
         "order the registry stores them in") {
  entt::registry Registry;
  const auto Place = [&Registry](float X) {
    const entt::entity Entity = Registry.create();
    Registry.emplace<SelectableComponent>(Entity, 0.1f, 0.1f);
    Registry.emplace<TransformComponent>(Entity, Vec3(X, 0.f, 0.f),
                                         Vec3::UnitY());
    return Entity;
  };
  Place(-5.f);  // left of the plane
  const entt::entity First = Place(1.f);
  const entt::entity Second = Place(2.f);
  // not selectable, so never a candidate
  Registry.emplace<TransformComponent>(Registry.create(),
                                       Vec3(1.5f, 0.f, 0.f), Vec3::UnitY());

  const ScreenBoxVolume RightOfZero =
      OnlyPlane(SimPlane::Through(Vec3::Zero(), Vec3::UnitX()));
  const Vec3 Viewer(0.f, 10.f, 0.f);
  CHECK(SelectablesInBox(Registry, RightOfZero, Viewer, nullptr) ==
        std::vector<entt::entity>{First, Second});

  // First's pick shape taken off and put back moves it behind Second in the
  // pool the view walks, so one of the two orders has to be sorted
  Registry.remove<SelectableComponent>(First);
  Registry.emplace<SelectableComponent>(First, 0.1f, 0.1f);
  CHECK(SelectablesInBox(Registry, RightOfZero, Viewer, nullptr) ==
        std::vector<entt::entity>{First, Second});
}

TEST_CASE("PickSelectable - a city's zone is picked where the zone stands, "
          "not only where the city does") {
  entt::registry Registry;
  const entt::entity City = PlaceSelectable(&Registry, Vec3(0.f, 0.f, 0.f));
  auto& Shape = Registry.get<SelectableComponent>(City);
  Shape.ZoneMiddle = Vec3(0.f, 0.f, 4.f);
  Shape.ZoneRadius = 2.f;
  const auto Along = [](float Z) {
    return SimRay(Vec3(-10.f, 0.5f, Z), Vec3::UnitX());
  };
  // the city itself, its zone, and the ground between and beyond them
  CHECK(PickSelectable(Registry, Along(0.f), kFarAway).Entity == City);
  CHECK(PickSelectable(Registry, Along(4.f), kFarAway).Entity == City);
  CHECK(PickSelectable(Registry, Along(5.5f), kFarAway).Entity == City);
  CHECK_FALSE(PickSelectable(Registry, Along(1.5f), kFarAway).HasEntity());
  CHECK_FALSE(PickSelectable(Registry, Along(7.f), kFarAway).HasEntity());
  // the zone is nearer than the city along a ray that meets both
  const SelectablePick Both = PickSelectable(
      Registry, SimRay(Vec3(0.f, 0.5f, -10.f), Vec3::UnitZ()), kFarAway);
  REQUIRE(Both.HasEntity());
  CHECK(Both.Distance == doctest::Approx(9.5f));
  // with no zone radius there is no zone
  Shape.ZoneRadius = 0.f;
  CHECK_FALSE(PickSelectable(Registry, Along(4.f), kFarAway).HasEntity());
}
