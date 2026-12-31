// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <set>
#include <string>

#include "DetachedRenderQueue.h"
#include "engine/core/SimMath.h"
#include "sim/SimTick.h"
#include "sim/TransformComponent.h"
#include "sim/WorldManager.h"

// which enemies a unit can reach is worked out by the simulation every tick
// (WorldManager::RefreshUnitRanges), from its own positions. it used to be an
// Ogre sphere query on the render thread, asked only when a unit spawned or
// moved, so none of these could run without a renderer and a stationary unit
// didn't notice an enemy walking up to it

namespace {
const Vec3 kOrigin(0.5f, 0.f, -5.f);
const Vec3 kSurfaceNormal(0.f, 1.f, 0.f);

// a unit that does no damage, so it can stand next to enemies for as many
// ticks as a test likes
entt::entity Place(WorldManager* WM, int OwnerID,
                   const Vec3& Position, float Range,
                   const std::string& Name) {
  return WM->CompFactory->SpawnUnit(SpawnUnitCommand(
      Name, "unit.gltf", Name + "_ent", Position, kSurfaceNormal,
      {BiomeType::Plains}, 100.f, Range, 0.f, OwnerID, 1.f));
}

std::set<entt::entity> InRangeOf(WorldManager* WM, entt::entity Unit) {
  const RangeCacheComponent* Range =
      WM->CompFactory->TryGetComponent<RangeCacheComponent>(Unit);
  REQUIRE(Range != nullptr);
  // each at most once
  const std::set<entt::entity> Unique(Range->EntitiesInRange.begin(),
                                      Range->EntitiesInRange.end());
  CHECK_EQ(Unique.size(), Range->EntitiesInRange.size());
  return Unique;
}

void MoveTo(WorldManager* WM, entt::entity Unit, const Vec3& Position) {
  TransformComponent* Transform =
      WM->CompFactory->TryGetComponent<TransformComponent>(Unit);
  REQUIRE(Transform != nullptr);
  Transform->Position = Position;
}
}  // namespace

TEST_CASE("UnitRange - an enemy within range is in a unit's range after one "
         "tick, with no renderer") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());

  const entt::entity A =
      Place(&WM, 1, kOrigin, 1.f, "range_near_a");
  const entt::entity B =
      Place(&WM, 2, kOrigin + Vec3(0.5f, 0.f, 0.f), 1.f, "range_near_b");
  WM.Step();

  CHECK(InRangeOf(&WM, A) == std::set<entt::entity>{B});
  CHECK(InRangeOf(&WM, B) == std::set<entt::entity>{A});
}

TEST_CASE("UnitRange - range is measured between positions, the boundary "
         "included") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());

  const entt::entity A = Place(&WM, 1, Vec3::Zero(), 1.f, "range_edge_a");
  const entt::entity OnEdge =
      Place(&WM, 2, Vec3(1.f, 0.f, 0.f), 0.f, "range_edge_on");
  const entt::entity Beyond =
      Place(&WM, 2, Vec3(0.f, 0.f, -1.25f), 0.f, "range_edge_beyond");
  WM.Step();

  CHECK(InRangeOf(&WM, A) == std::set<entt::entity>{OnEdge});
  CHECK(InRangeOf(&WM, Beyond).empty());
}

TEST_CASE("UnitRange - each unit reaches as far as its own range, so one can "
         "reach a unit that can't reach back") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());

  const entt::entity Long = Place(&WM, 1, kOrigin, 2.f, "range_long");
  const entt::entity Short = Place(
      &WM, 2, kOrigin + Vec3(1.f, 0.f, 0.f), 0.5f, "range_short");
  WM.Step();

  CHECK(InRangeOf(&WM, Long) == std::set<entt::entity>{Short});
  CHECK(InRangeOf(&WM, Short).empty());
}

TEST_CASE("UnitRange - a unit's own side is never in its range") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());

  const entt::entity A = Place(&WM, 1, kOrigin, 1.f, "range_friend_a");
  const entt::entity B = Place(&WM, 1, kOrigin, 1.f, "range_friend_b");
  WM.Step();

  CHECK(InRangeOf(&WM, A).empty());
  CHECK(InRangeOf(&WM, B).empty());
}

TEST_CASE("UnitRange - a unit standing still notices an enemy that walks "
         "into range, and forgets it once it walks out") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());

  const entt::entity Sentry =
      Place(&WM, 1, kOrigin, 1.f, "range_walk_sentry");
  const entt::entity Walker = Place(
      &WM, 2, kOrigin + Vec3(5.f, 0.f, 0.f), 0.1f, "range_walk_walker");
  WM.Step();
  REQUIRE(InRangeOf(&WM, Sentry).empty());

  // nothing tells the sentry the walker moved. it used to need exactly that
  MoveTo(&WM, Walker, kOrigin + Vec3(0.5f, 0.f, 0.f));
  WM.Step();
  CHECK(InRangeOf(&WM, Sentry) == std::set<entt::entity>{Walker});

  MoveTo(&WM, Walker, kOrigin + Vec3(3.f, 0.f, 0.f));
  WM.Step();
  CHECK(InRangeOf(&WM, Sentry).empty());
}

TEST_CASE("UnitRange - a city is not something a unit can reach") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());

  const entt::entity Unit = Place(&WM, 1, kOrigin, 1.f, "range_city_u");
  WM.CompFactory->SpawnCity(SpawnCityCommand(
      "range_city_c", "unit.gltf", "range_city_c_ent", kOrigin,
      kSurfaceNormal, {BiomeType::Plains}, 30, 2));
  WM.Step();

  CHECK(InRangeOf(&WM, Unit).empty());
}

TEST_CASE("UnitRange - a destroyed unit drops out of the ranges it was in") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());

  const entt::entity A = Place(&WM, 1, kOrigin, 1.f, "range_gone_a");
  const entt::entity B = Place(&WM, 2, kOrigin, 1.f, "range_gone_b");
  WM.Step();
  REQUIRE(InRangeOf(&WM, A) == std::set<entt::entity>{B});

  WM.CompFactory->CommandQueue->Enqueue(DestroyEntityCommand(B, 2));
  WM.Step();

  CHECK(InRangeOf(&WM, A).empty());
}

TEST_CASE("UnitRange - a unit placed by a spawn command fights in the tick "
         "that builds it") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());

  const entt::entity Defender =
      Place(&WM, 2, kOrigin, 1.f, "range_first_defender");
  WM.Step();

  // the way the game places one: a command from the instance thread, built
  // when the world thread next dispatches its command queue. the old range
  // check was answered by the render side, so a new unit couldn't hit
  // anything until a frame or more after it appeared
  WM.CompFactory->CommandQueue->Enqueue(SpawnUnitCommand(
      "range_first_attacker", "unit.gltf", "range_first_attacker_ent",
      kOrigin, kSurfaceNormal, {BiomeType::Plains}, 100.f, 1.f, 8.f, 1,
      1.f));
  WM.Step();  // one swing: Damage(8) for one tick

  const HealthComponent* Health =
      WM.CompFactory->TryGetComponent<HealthComponent>(Defender);
  REQUIRE(Health != nullptr);
  CHECK(Health->Health == doctest::Approx(100.f - 8.f * kSimTickSeconds));
}

TEST_CASE("UnitRange - every other side's units are in range, from any "
         "number of sides, and none of the unit's own") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());

  const entt::entity A = Place(&WM, 1, kOrigin, 1.f, "range_sides_a");
  const entt::entity Friend =
      Place(&WM, 1, kOrigin + Vec3(0.2f, 0.f, 0.f), 1.f, "range_sides_f");
  const entt::entity B =
      Place(&WM, 2, kOrigin + Vec3(0.4f, 0.f, 0.f), 1.f, "range_sides_b");
  const entt::entity C =
      Place(&WM, 3, kOrigin + Vec3(0.f, 0.f, 0.6f), 1.f, "range_sides_c");
  Place(&WM, 3, kOrigin + Vec3(4.f, 0.f, 0.f), 1.f, "range_sides_far");
  WM.Step();

  CHECK(InRangeOf(&WM, A) == std::set<entt::entity>{B, C});
  CHECK(InRangeOf(&WM, Friend) == std::set<entt::entity>{B, C});
  CHECK(InRangeOf(&WM, B) == std::set<entt::entity>{A, Friend, C});
}

TEST_CASE("UnitRange - a side that loses its last unit and then gets a new "
         "one is found again") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());

  const entt::entity A = Place(&WM, 1, kOrigin, 1.f, "range_back_a");
  const entt::entity B = Place(&WM, 2, kOrigin, 1.f, "range_back_b");
  WM.Step();
  REQUIRE(InRangeOf(&WM, A) == std::set<entt::entity>{B});

  WM.CompFactory->CommandQueue->Enqueue(DestroyEntityCommand(B, 2));
  WM.Step();
  REQUIRE(InRangeOf(&WM, A).empty());

  const entt::entity Again = Place(&WM, 2, kOrigin, 1.f, "range_back_again");
  WM.Step();
  CHECK(InRangeOf(&WM, A) == std::set<entt::entity>{Again});
}
