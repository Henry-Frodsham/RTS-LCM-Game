// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <entt/entt.hpp>

#include "DetachedRenderQueue.h"
#include "ECSHelper.h"
#include "ErrorReporter.h"
#include "Player.h"
#include "SimMath.h"
#include "TransformComponent.h"
#include "TraversalComponents.h"
#include "UnitComponents.h"

// three things decide where a unit looks: the path it is walking, a click
// ordering it to face somewhere, and whoever is currently hitting it. the
// first two hand the same geometry to ComputeSurfaceFacing and the third
// picks its target with ShouldFaceNewAttacker, so those two are where the
// behaviour actually lives and where it can be checked

// ---------------------------------------------------------- the geometry

TEST_CASE("ComputeSurfaceFacing - points at the target along the surface") {
  // a unit at the north pole of a unit sphere, so the surface normal is +Y
  // and the tangent plane is the XZ plane
  const Vec3 From(0.f, 1.f, 0.f);
  const Vec3 Up(0.f, 1.f, 0.f);

  Vec3 Forward;
  REQUIRE(ComputeSurfaceFacing(From, From + Vec3(2.f, 0.f, 0.f), Up,
                               &Forward));

  CHECK(Forward.x == doctest::Approx(1.f));
  CHECK(Forward.y == doctest::Approx(0.f));
  CHECK(Forward.z == doctest::Approx(0.f));
}

TEST_CASE("ComputeSurfaceFacing - the result is always unit length, so it can "
         "be fed straight to the front arc check") {
  const Vec3 From(0.f, 1.f, 0.f);
  const Vec3 Up(0.f, 1.f, 0.f);

  Vec3 Forward;
  REQUIRE(ComputeSurfaceFacing(From, From + Vec3(90.f, 0.f, -30.f), Up,
                               &Forward));

  CHECK(Forward.Length() == doctest::Approx(1.f));
}

TEST_CASE("ComputeSurfaceFacing - the component along the surface normal is "
         "projected away rather than tilting the unit") {
  const Vec3 From(0.f, 1.f, 0.f);
  const Vec3 Up(0.f, 1.f, 0.f);

  // a target well above the tangent plane, which is what a unit looking at
  // something further up a slope hands over
  Vec3 Forward;
  REQUIRE(ComputeSurfaceFacing(From, From + Vec3(0.f, 8.f, 3.f), Up,
                               &Forward));

  CHECK(Forward.y == doctest::Approx(0.f));
  CHECK(Forward.z == doctest::Approx(1.f));
}

TEST_CASE("ComputeSurfaceFacing - a target directly overhead leaves the "
         "existing direction alone rather than inventing one") {
  const Vec3 From(0.f, 1.f, 0.f);
  const Vec3 Up(0.f, 1.f, 0.f);

  Vec3 Forward(0.f, 0.f, 1.f);
  CHECK_FALSE(ComputeSurfaceFacing(From, From + Vec3(0.f, 5.f, 0.f), Up,
                                   &Forward));

  // untouched, not zeroed - the way it was already facing beats an arbitrary
  // new direction
  CHECK(Forward.z == doctest::Approx(1.f));
}

TEST_CASE("ComputeSurfaceFacing - a target on top of the unit leaves the "
         "existing direction alone") {
  const Vec3 From(0.f, 1.f, 0.f);
  const Vec3 Up(0.f, 1.f, 0.f);

  Vec3 Forward(1.f, 0.f, 0.f);
  CHECK_FALSE(ComputeSurfaceFacing(From, From, Up, &Forward));
  CHECK(Forward.x == doctest::Approx(1.f));
}

TEST_CASE("ComputeSurfaceFacing - a null output is refused rather than "
         "crashing") {
  CHECK_FALSE(ComputeSurfaceFacing(Vec3::Zero(), Vec3(1.f, 0.f, 0.f),
                                   Vec3::UnitY(), nullptr));
}

// ------------------------------------------------------ the front arc

TEST_CASE("IsTargetWithinFrontArc - a target ahead of the attacker is in "
         "front") {
  CHECK(IsTargetWithinFrontArc(Vec3(0.f, 0.f, 1.f), Vec3::Zero(),
                               Vec3(0.f, 0.f, 3.f)));
}

TEST_CASE("IsTargetWithinFrontArc - a target behind the attacker is not") {
  CHECK_FALSE(IsTargetWithinFrontArc(Vec3(0.f, 0.f, 1.f), Vec3::Zero(),
                                     Vec3(0.f, 0.f, -3.f)));
}

TEST_CASE("IsTargetWithinFrontArc - the whole front hemisphere counts, so a "
         "target off to one side but slightly ahead is in front") {
  CHECK(IsTargetWithinFrontArc(Vec3(0.f, 0.f, 1.f), Vec3::Zero(),
                               Vec3(5.f, 0.f, 0.1f)));
  CHECK_FALSE(IsTargetWithinFrontArc(Vec3(0.f, 0.f, 1.f), Vec3::Zero(),
                                     Vec3(5.f, 0.f, -0.1f)));
}

TEST_CASE("IsTargetWithinFrontArc - a target on top of the attacker always "
         "counts, since it has no direction to be behind in") {
  CHECK(IsTargetWithinFrontArc(Vec3(0.f, 0.f, 1.f), Vec3(1.f, 2.f, 3.f),
                               Vec3(1.f, 2.f, 3.f)));
}

// ------------------------------------------------- who a defender turns on

TEST_CASE("ShouldFaceNewAttacker - a unit not already engaged turns on "
         "whoever hit it") {
  CHECK(ShouldFaceNewAttacker(nullptr, false));
}

TEST_CASE("ShouldFaceNewAttacker - a second attacker does not take a defender "
         "off the one that got there first") {
  const AttackedByComponent Engaged(static_cast<entt::entity>(7), 1.5f);
  CHECK_FALSE(ShouldFaceNewAttacker(&Engaged, /*ExistingIsAlive=*/true));
}

TEST_CASE("ShouldFaceNewAttacker - a defender is freed once the attacker "
         "holding it is dead") {
  const AttackedByComponent Engaged(static_cast<entt::entity>(7), 1.5f);
  CHECK(ShouldFaceNewAttacker(&Engaged, /*ExistingIsAlive=*/false));
}

// ------------------------------------------------------ the click to face

namespace {
// a unit complete enough for ECSHelper::ValidateEntityFacing to act on: an
// owner to check, a position to measure from, and a direction to overwrite.
// no scene node - turning is decided entirely on the simulation side
entt::entity MakeFacingUnit(entt::registry* Registry, Player* Owner,
                            const Vec3& WorldPos) {
  const entt::entity Entity = Registry->create();
  Registry->emplace<OwnershipComponent>(Entity, 1, Owner);
  Registry->emplace<TransformComponent>(Entity, WorldPos, Vec3::UnitY());
  Registry->emplace<FacingComponent>(Entity, Vec3(0.f, 0.f, 1.f));
  return Entity;
}
}  // namespace

TEST_CASE("TryFaceEntityEvent - an owned unit turns to look at the point "
         "that was clicked") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());
  Player Owner(1);

  // standing on a surface facing +Y, so the tangent plane is XZ
  const entt::entity Unit = MakeFacingUnit(&Registry, &Owner, Vec3::Zero());

  Factory.FactoryQueue->Enqueue(
      TryFaceEntityEvent(Unit, Vec3(5.f, 0.f, 0.f), &Owner));
  Factory.FactoryQueue->Dispatch();

  FacingComponent* Facing = Factory.TryGetComponent<FacingComponent>(Unit);
  REQUIRE(Facing != nullptr);
  CHECK(Facing->Forward.x == doctest::Approx(1.f));
  CHECK(Facing->Forward.z == doctest::Approx(0.f));
}

TEST_CASE("TryFaceEntityEvent - another player cannot turn a unit that is "
         "not theirs") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());
  Player Owner(1);
  Player Rival(2);

  const entt::entity Unit = MakeFacingUnit(&Registry, &Owner, Vec3::Zero());

  Factory.FactoryQueue->Enqueue(
      TryFaceEntityEvent(Unit, Vec3(5.f, 0.f, 0.f), &Rival));
  Factory.FactoryQueue->Dispatch();

  FacingComponent* Facing = Factory.TryGetComponent<FacingComponent>(Unit);
  REQUIRE(Facing != nullptr);
  // still pointing the way it started
  CHECK(Facing->Forward.z == doctest::Approx(1.f));
}

TEST_CASE("TryFaceEntityEvent - a unit with no FacingComponent is skipped "
         "rather than failing the order") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());
  Player Owner(1);

  // a city, say - selectable and owned, but with nothing to turn
  const entt::entity Building = Registry.create();
  Registry.emplace<OwnershipComponent>(Building, 1, &Owner);
  Registry.emplace<TransformComponent>(Building, Vec3::Zero(), Vec3::UnitY());

  Factory.FactoryQueue->Enqueue(
      TryFaceEntityEvent(Building, Vec3(5.f, 0.f, 0.f), &Owner));
  CHECK_NOTHROW(Factory.FactoryQueue->Dispatch());
}

TEST_CASE("TryFaceEntityEvent - a destroyed entity is ignored") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());
  Player Owner(1);

  const entt::entity Unit = MakeFacingUnit(&Registry, &Owner, Vec3::Zero());
  Registry.destroy(Unit);

  Factory.FactoryQueue->Enqueue(
      TryFaceEntityEvent(Unit, Vec3(5.f, 0.f, 0.f), &Owner));
  CHECK_NOTHROW(Factory.FactoryQueue->Dispatch());
}
