// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <vector>  // NOLINT(build/include_order)

#include "DetachedRenderQueue.h"
#include "Player.h"
#include "SimMath.h"
#include "TraversalComponents.h"
#include "WorldManager.h"

namespace {
// same world-space position for both entities so the attacker's arbitrary
// facing direction is always within the front-arc check (WorldManager's
// IsTargetWithinFrontArc auto-passes when the target is effectively on top
// of the attacker)
const Vec3 kSharedPosition(0.5f, 0.f, -5.f);
const Vec3 kSurfaceNormal(0.f, 1.f, 0.f);
}  // namespace

TEST_CASE("WorldManager - SpawnUnit gives a unit its combat components "
         "the moment it returns") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  Player Owner(1);

  const entt::entity Entity = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_combat_setup", "Sphere.mesh",
      "wm_combat_setup_ent", kSharedPosition,
      kSurfaceNormal, &Owner, {BiomeType::Plains},
      100.f, 10.f, 5.f, 1, 3.f));
  WM.update(0.f);

  HealthComponent* HC = WM.CompFactory->TryGetComponent<HealthComponent>(Entity);
  MeleeAttackComponent* AC =
      WM.CompFactory->TryGetComponent<MeleeAttackComponent>(Entity);
  RangeCacheComponent* RC =
      WM.CompFactory->TryGetComponent<RangeCacheComponent>(Entity);

  REQUIRE(HC != nullptr);
  REQUIRE(AC != nullptr);
  REQUIRE(RC != nullptr);
  CHECK(HC->Health == 100.f);
  CHECK(AC->Damage == 5.f);
  CHECK(RC->Range == 10.f);
  CHECK(RC->EntitiesInRange.empty());
}

TEST_CASE("WorldManager - a new unit knows where it stands from its first "
         "tick, without waiting for its scene node") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  Player Owner(1);

  const entt::entity Entity = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_transform_setup", "Sphere.mesh",
      "wm_transform_setup_ent", kSharedPosition,
      kSurfaceNormal, &Owner, {BiomeType::Plains},
      100.f, 10.f, 5.f, 1, 3.f));
  WM.update(0.f);

  TransformComponent* Transform =
      WM.CompFactory->TryGetComponent<TransformComponent>(Entity);
  REQUIRE(Transform != nullptr);
  CHECK(Transform->Position == kSharedPosition);
  CHECK(Transform->Up == kSurfaceNormal);
}

TEST_CASE("WorldManager - combat evaluation applies attacker damage to a "
         "defender placed in its range cache") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  Player AttackerOwner(1);
  Player DefenderOwner(2);

  const entt::entity Attacker = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_attacker", "Sphere.mesh",
      "wm_attacker_ent", kSharedPosition,
      kSurfaceNormal, &AttackerOwner,
      {BiomeType::Plains}, 100.f, 10.f, 8.f, 1,
      3.f));
  const entt::entity Defender = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_defender", "Sphere.mesh",
      "wm_defender_ent", kSharedPosition,
      kSurfaceNormal, &DefenderOwner,
      {BiomeType::Plains}, 40.f, 10.f, 0.f, 2,
      3.f));
  WM.update(0.f);

  RangeCacheComponent* AttackerRange =
      WM.CompFactory->TryGetComponent<RangeCacheComponent>(Attacker);
  REQUIRE(AttackerRange != nullptr);
  CHECK(AttackerRange->EntitiesInRange.count(Defender) == 1);

  WM.update(0.5f);  // Damage(8) * DT(0.5) == 4

  HealthComponent* DefenderHealth =
      WM.CompFactory->TryGetComponent<HealthComponent>(Defender);
  REQUIRE(DefenderHealth != nullptr);
  CHECK(DefenderHealth->Health == 36.f);
}

namespace {
// one attacker facing +Z at kSharedPosition, one defender a unit away at
// Offset, well inside both their ranges of 10. returns the defender's health after a single half second tick. the
// front-arc check reads the simulation's own transforms, so this needs no
// scene nodes - before units had a TransformComponent the check was skipped
// whenever a node was missing, which in these tests was always
float DefenderHealthAfterOneTick(const std::string& Name,
                                 const Vec3& Offset) {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  Player AttackerOwner(1);
  Player DefenderOwner(2);

  const entt::entity Attacker = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      Name + "_attacker", "Sphere.mesh",
      Name + "_attacker_ent", kSharedPosition,
      kSurfaceNormal, &AttackerOwner,
      {BiomeType::Plains}, 100.f, 10.f, 8.f, 1,
      3.f));
  const entt::entity Defender = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      Name + "_defender", "Sphere.mesh",
      Name + "_defender_ent",
      kSharedPosition + Offset, kSurfaceNormal,
      &DefenderOwner, {BiomeType::Plains}, 40.f,
      10.f, 0.f, 2, 3.f));
  WM.update(0.f);

  FacingComponent* Facing =
      WM.CompFactory->TryGetComponent<FacingComponent>(Attacker);
  RangeCacheComponent* AttackerRange =
      WM.CompFactory->TryGetComponent<RangeCacheComponent>(Attacker);
  REQUIRE(Facing != nullptr);
  REQUIRE(AttackerRange != nullptr);
  Facing->Forward = Vec3(0.f, 0.f, 1.f);
  CHECK(AttackerRange->EntitiesInRange.count(Defender) == 1);

  WM.update(0.5f);  // Damage(8) * DT(0.5) == 4, if it lands

  HealthComponent* DefenderHealth =
      WM.CompFactory->TryGetComponent<HealthComponent>(Defender);
  REQUIRE(DefenderHealth != nullptr);
  return DefenderHealth->Health;
}
}  // namespace

TEST_CASE("WorldManager - an attacker damages a defender standing in front "
         "of it") {
  CHECK(DefenderHealthAfterOneTick("wm_arc_front",
                                   Vec3(0.f, 0.f, 1.f)) == 36.f);
}

TEST_CASE("WorldManager - an attacker does not damage a defender standing "
         "behind it, even one in its range") {
  CHECK(DefenderHealthAfterOneTick("wm_arc_behind",
                                   Vec3(0.f, 0.f, -1.f)) == 40.f);
}

TEST_CASE("WorldManager - a defender destroyed by lethal damage is removed "
         "from the registry") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  Player AttackerOwner(1);
  Player DefenderOwner(2);

  const entt::entity Attacker = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_lethal_attacker", "Sphere.mesh",
      "wm_lethal_attacker_ent", kSharedPosition,
      kSurfaceNormal, &AttackerOwner,
      {BiomeType::Plains}, 100.f, 10.f, 50.f, 1,
      3.f));
  const entt::entity Defender = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_lethal_defender", "Sphere.mesh",
      "wm_lethal_defender_ent", kSharedPosition,
      kSurfaceNormal, &DefenderOwner,
      {BiomeType::Plains}, 10.f, 10.f, 0.f, 2,
      3.f));
  WM.update(0.f);

  RangeCacheComponent* AttackerRange =
      WM.CompFactory->TryGetComponent<RangeCacheComponent>(Attacker);
  REQUIRE(AttackerRange != nullptr);
  CHECK(AttackerRange->EntitiesInRange.count(Defender) == 1);

  WM.update(1.f);  // Damage(50) * DT(1) far exceeds the defender's 10 HP

  HealthComponent* DefenderHealth =
      WM.CompFactory->TryGetComponent<HealthComponent>(Defender);
  CHECK(DefenderHealth == nullptr);
}

// the attacker is created last, so its components sit at the end of every
// pool. killing a defender used to destroy it mid-loop, which moved the
// attacker's components into the defender's freed slots while the loop was
// still holding references to them - and walking the attacker's own range
// cache. that is undefined behaviour which, under MSVC's std::set, happens to
// keep working, so this can't reliably catch it; it guards the outcome. the
// next test catches the same mistake through its visible symptom
TEST_CASE("WorldManager - an attacker that kills several defenders in one "
         "tick removes all of them and is itself unaffected") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  Player AttackerOwner(1);
  Player DefenderOwner(2);

  const entt::entity First = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_multi_first", "Sphere.mesh",
      "wm_multi_first_ent", kSharedPosition,
      kSurfaceNormal, &DefenderOwner,
      {BiomeType::Plains}, 10.f, 10.f, 0.f, 2,
      3.f));
  const entt::entity Second = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_multi_second", "Sphere.mesh",
      "wm_multi_second_ent", kSharedPosition,
      kSurfaceNormal, &DefenderOwner,
      {BiomeType::Plains}, 10.f, 10.f, 0.f, 2,
      3.f));
  const entt::entity Attacker = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_multi_attacker", "Sphere.mesh",
      "wm_multi_attacker_ent", kSharedPosition,
      kSurfaceNormal, &AttackerOwner,
      {BiomeType::Plains}, 100.f, 10.f, 50.f, 1,
      3.f));
  WM.update(0.f);

  RangeCacheComponent* AttackerRange =
      WM.CompFactory->TryGetComponent<RangeCacheComponent>(Attacker);
  REQUIRE(AttackerRange != nullptr);
  CHECK(AttackerRange->EntitiesInRange.count(First) == 1);
  CHECK(AttackerRange->EntitiesInRange.count(Second) == 1);

  WM.update(1.f);  // 50 damage each, far past both defenders' 10 HP

  CHECK_FALSE(WM.CompFactory->IsValidEntity(First));
  CHECK_FALSE(WM.CompFactory->IsValidEntity(Second));

  REQUIRE(WM.CompFactory->IsValidEntity(Attacker));
  HealthComponent* AttackerHealth =
      WM.CompFactory->TryGetComponent<HealthComponent>(Attacker);
  MeleeAttackComponent* AttackerAttack =
      WM.CompFactory->TryGetComponent<MeleeAttackComponent>(Attacker);
  AttackerRange =
      WM.CompFactory->TryGetComponent<RangeCacheComponent>(Attacker);
  REQUIRE(AttackerHealth != nullptr);
  REQUIRE(AttackerAttack != nullptr);
  REQUIRE(AttackerRange != nullptr);
  CHECK(AttackerHealth->Health == 100.f);
  CHECK(AttackerAttack->Damage == 50.f);
  CHECK(AttackerRange->Range == 10.f);
}

// the view walks its units from the last created to the first. Killer is
// created last, so it is visited first; it kills Victim, created first. a
// destroy at that moment moved Killer (the last unit) into Victim's slot,
// ahead of where the loop was going next, so Killer was visited - and attacked
// - a second time in the same tick. Bystander, created between them and in
// range of Killer, takes the damage that shows how many times it swung
TEST_CASE("WorldManager - an attacker that kills a unit created before it "
         "still attacks only once that tick") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  Player AttackerOwner(1);
  Player DefenderOwner(2);

  const entt::entity Victim = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_once_victim", "Sphere.mesh",
      "wm_once_victim_ent", kSharedPosition,
      kSurfaceNormal, &DefenderOwner,
      {BiomeType::Plains}, 10.f, 10.f, 0.f, 2,
      3.f));
  const entt::entity Bystander = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_once_bystander", "Sphere.mesh",
      "wm_once_bystander_ent", kSharedPosition,
      kSurfaceNormal, &DefenderOwner,
      {BiomeType::Plains}, 1000.f, 10.f, 0.f, 2,
      3.f));
  const entt::entity Killer = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_once_killer", "Sphere.mesh",
      "wm_once_killer_ent", kSharedPosition,
      kSurfaceNormal, &AttackerOwner,
      {BiomeType::Plains}, 100.f, 10.f, 50.f, 1,
      3.f));
  WM.update(0.f);

  RangeCacheComponent* KillerRange =
      WM.CompFactory->TryGetComponent<RangeCacheComponent>(Killer);
  REQUIRE(KillerRange != nullptr);
  CHECK(KillerRange->EntitiesInRange.count(Victim) == 1);
  CHECK(KillerRange->EntitiesInRange.count(Bystander) == 1);

  WM.update(1.f);  // one swing: 50 to each

  CHECK_FALSE(WM.CompFactory->IsValidEntity(Victim));
  HealthComponent* BystanderHealth =
      WM.CompFactory->TryGetComponent<HealthComponent>(Bystander);
  REQUIRE(BystanderHealth != nullptr);
  CHECK(BystanderHealth->Health == 950.f);
}

// two attackers on one defender: the first kills it, and the second must not
// go on attacking (or killing again) a unit that is already dead this tick
TEST_CASE("WorldManager - a defender killed this tick is not attacked again "
         "by a second attacker in the same tick") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  Player AttackerOwner(1);
  Player DefenderOwner(2);

  const entt::entity Defender = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_shared_defender", "Sphere.mesh",
      "wm_shared_defender_ent", kSharedPosition,
      kSurfaceNormal, &DefenderOwner,
      {BiomeType::Plains}, 10.f, 10.f, 0.f, 2,
      3.f));
  const entt::entity AttackerA = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_shared_attacker_a", "Sphere.mesh",
      "wm_shared_attacker_a_ent", kSharedPosition,
      kSurfaceNormal, &AttackerOwner,
      {BiomeType::Plains}, 100.f, 10.f, 50.f, 1,
      3.f));
  const entt::entity AttackerB = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_shared_attacker_b", "Sphere.mesh",
      "wm_shared_attacker_b_ent", kSharedPosition,
      kSurfaceNormal, &AttackerOwner,
      {BiomeType::Plains}, 100.f, 10.f, 50.f, 1,
      3.f));
  WM.update(0.f);

  CHECK(WM.CompFactory->TryGetComponent<RangeCacheComponent>(AttackerA)
            ->EntitiesInRange.count(Defender) == 1);
  CHECK(WM.CompFactory->TryGetComponent<RangeCacheComponent>(AttackerB)
            ->EntitiesInRange.count(Defender) == 1);

  WM.update(1.f);

  CHECK_FALSE(WM.CompFactory->IsValidEntity(Defender));
  CHECK(WM.CompFactory->IsValidEntity(AttackerA));
  CHECK(WM.CompFactory->IsValidEntity(AttackerB));
}

// ownership used to wait for the render side: its creation event requeued
// itself every frame until the scene node's reply had arrived, so this had to
// pump the render queue first. SpawnCity now adds it before it returns,
// render side or not
TEST_CASE("WorldManager - unit production ticks progress into the owning "
         "player's results from the first tick") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  Player Producer(1);

  WM.CompFactory->SpawnCity(SpawnCityCommand(
      "wm_producer", "Sphere.mesh", "wm_producer_ent", kSharedPosition,
      kSurfaceNormal, &Producer, {BiomeType::Plains}, 60, 1));

  WM.update(0.f);
  WM.update(0.5f);  // (60 unit/min / 60) * 100 * 0.5s == 50 progress
  Producer.AddUnitProgress(WM.CompFactory->TakeUnitProgress(1));

  CHECK(Producer.UnitProdProg == 50.f);
}

// the progress waits in the simulation until the player's instance takes it,
// summed across the ticks in between, and is only handed out once
TEST_CASE("WorldManager - unit progress waits per player until taken, "
         "summed across ticks") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  Player Producer(1);

  WM.CompFactory->SpawnCity(SpawnCityCommand(
      "wm_saver", "Sphere.mesh", "wm_saver_ent", kSharedPosition,
      kSurfaceNormal, &Producer, {BiomeType::Plains}, 60, 1));

  WM.update(0.f);
  WM.update(0.25f);
  WM.update(0.25f);  // two ticks of 25 progress

  CHECK(WM.CompFactory->TakeUnitProgress(2) == 0.f);  // nobody else's
  CHECK(WM.CompFactory->TakeUnitProgress(1) == 50.f);
  CHECK(WM.CompFactory->TakeUnitProgress(1) == 0.f);  // already taken
}

// a unit killed in combat leaves the simulation the same way as one destroyed
// on order (ECSHelper::DestroyEntity), so a player who had it selected is
// told, rather than finding out by checking the registry themselves
TEST_CASE("WorldManager - a selected unit killed in combat is reported to "
         "the player who selected it") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  Player AttackerOwner(1);
  Player DefenderOwner(2);

  const entt::entity Victim = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_selected_victim", "Sphere.mesh", "wm_selected_victim_ent",
      kSharedPosition, kSurfaceNormal, &DefenderOwner, {BiomeType::Plains},
      10.f, 10.f, 0.f, 2, 3.f));
  WM.CompFactory->SpawnUnit(SpawnUnitCommand(
      "wm_selected_killer", "Sphere.mesh", "wm_selected_killer_ent",
      kSharedPosition, kSurfaceNormal, &AttackerOwner, {BiomeType::Plains},
      100.f, 10.f, 50.f, 1, 3.f));

  // the defender's owner clicks straight down onto the two of them, and gets
  // the victim: on a tie the lower entity is picked
  WM.CompFactory->CommandQueue->Enqueue(SelectAtCursorCommand(
      2, SimRay(kSharedPosition + kSurfaceNormal, -kSurfaceNormal), false));
  WM.update(0.f);
  REQUIRE(WM.CompFactory->SelectionOf(2) == std::vector<entt::entity>{Victim});
  WM.CompFactory->TakeSelectionResults(2);

  WM.update(1.f);  // one swing of 50 against 10 health

  REQUIRE_FALSE(WM.CompFactory->IsValidEntity(Victim));
  const std::vector<SelectionResult> Results =
      WM.CompFactory->TakeSelectionResults(2);
  REQUIRE(Results.size() == 1);
  CHECK(Results[0].Selection.empty());
  CHECK(WM.CompFactory->TakeSelectionResults(1).empty());
}
