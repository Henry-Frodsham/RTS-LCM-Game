// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <entt/entt.hpp>
#include <set>     // NOLINT(build/include_order)
#include <vector>  // NOLINT(build/include_order)

// float health for units
struct HealthComponent {
  float Health;
  float MaxHealth;
  HealthComponent(float HP, float MaxHP) : Health(HP), MaxHealth(MaxHP) {}
};

// present only while a unit has been in a fight in the last few seconds -
// dealing damage as well as taking it, since a player watching their own unit
// swing needs to see which way it is pointing every bit as much as they need
// to see what is left of the thing it is hitting. removed again once
// Remaining runs out.
//
// its presence is one of the two things that put a unit's health bar and
// facing arrow on screen, the other being SelectedComponent. a unit nobody
// is looking at and nobody is fighting carries neither, and so draws nothing
struct InCombatComponent {
  float Remaining;
  explicit InCombatComponent(float Seconds) : Remaining(Seconds) {}
};

// present on a unit that is under attack, naming the one attacker it has
// turned to face. Remaining is refreshed every time that attacker lands
// another hit, so the component falls away shortly after the assault stops
struct AttackedByComponent {
  entt::entity Attacker;
  float Remaining;
  AttackedByComponent(entt::entity By, float Seconds)
      : Attacker(By), Remaining(Seconds) {}
};

// whether a hit that has just landed should take over which attacker the
// defender is facing.
//
// the first attacker to land a hit keeps the defender for as long as it keeps
// hitting: a second attacker joining does not get to spin the defender round,
// or a unit being swarmed would turn to a different enemy every tick and
// never bring its front arc to bear on any of them.
//
// ExistingIsAlive is passed in rather than looked up because the registry is
// WorldManager's to read - keeping the rule itself a plain decision is what
// makes it checkable on its own
inline bool ShouldFaceNewAttacker(const AttackedByComponent* Current,
                                  bool ExistingIsAlive) {
  return Current == nullptr || !ExistingIsAlive;
}

// attacker unit behaviour definer
struct MeleeAttackComponent {
  float Damage;
  explicit MeleeAttackComponent(float D) : Damage(D) {}
};

// the enemy units within Range, in an order that depends only on the
// simulation's own state, so combat visits them the same way on every
// machine (SpatialIndex::QueryRadius). refilled every tick by
// WorldManager::RefreshUnitRanges. a vector kept between ticks rather than a
// set rebuilt each one, which was a quarter of a large battle's tick
struct RangeCacheComponent {
  std::vector<entt::entity> EntitiesInRange;
  float Range;
  explicit RangeCacheComponent(float R) : Range(R) {}
};
