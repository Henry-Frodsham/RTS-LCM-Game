// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <entt/entt.hpp>

#include "CommonGameObjectComponents.h"
#include "SimMath.h"
#include "TransformComponent.h"
#include "UnitPicking.h"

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
