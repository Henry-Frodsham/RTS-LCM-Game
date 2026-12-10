// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <deque>
#include <unordered_map>
#include <utility>
#include <vector>

#include "sim/Biome.h"
#include "sim/Pathfinder.h"
#include "core/SimMath.h"

// store existable/movable biomes as a map, for fast checks on movement or
// placement queries

// entity has this if it cant move, sets restrictions on where it can move
// also owns the entity's active movement state - the remaining path is
// walked tile by tile in WorldManager::AdvanceMovingEntities
struct MovableComponent {
  std::unordered_map<BiomeType, bool> MovableBiomes;
  float Speed;                // world units/sec
  std::deque<uint32_t> Path;  // remaining tile IDs to visit, front() = next

  // path a hold-to-preview drag last resolved to, purely for display - never
  // touched by AdvanceMovingEntities, so a preview can never affect a real
  // move already in progress (or vice versa)
  std::deque<uint32_t> PreviewPath;

  explicit MovableComponent(const std::vector<BiomeType>& AllowedTypes,
                            float MoveSpeed = 3.f)
      : Speed(MoveSpeed) {
    for (int i = 0; i < static_cast<int>(BiomeType::Count); ++i) {
      MovableBiomes[static_cast<BiomeType>(i)] = false;
    }
    for (BiomeType Type : AllowedTypes) {
      MovableBiomes[Type] = true;
    }
  }

  bool IsMoving() const { return !Path.empty(); }

  // whether this can walk on Biome. false for a value outside the enum,
  // rather than throwing the way MovableBiomes.at() would
  bool CanMoveOn(BiomeType Biome) const {
    const auto Found = MovableBiomes.find(Biome);
    return Found != MovableBiomes.end() && Found->second;
  }
};

// current facing direction, a unit-length vector tangent to the globe
// surface at the entity's position. seeded from an arbitrary tangent of the
// spawn surface normal (a fresh unit has no movement history to derive a
// direction from) and updated from the movement delta each step of
// WorldManager::AdvanceMovingEntities - stays fixed while stationary so a
// unit keeps facing the way it last walked
struct FacingComponent {
  Vec3 Forward;
  explicit FacingComponent(Vec3 InitialForward) : Forward(InitialForward) {}
};

// the direction a unit standing at FromPos, on a surface whose normal is Up,
// has to face in order to look at TargetPos. the raw chord between the two is
// projected onto the tangent plane, because Forward has to stay a unit length
// tangent vector for IsTargetWithinFrontArc to mean anything and for
// ComputeFacingOrientation to build a sane arrow orientation out of it.
//
// three separate things now decide where a unit looks - walking a path,
// obeying a click, and turning on whoever is hitting it - and all three need
// exactly this, so it lives next to the component it produces rather than
// being written out three times.
//
// returns false when the target is directly above or below and there is no
// tangent direction to be had, leaving OutForward untouched: the direction
// the unit is already facing is a better answer than an arbitrary new one
inline bool ComputeSurfaceFacing(const Vec3& FromPos, const Vec3& TargetPos,
                                 const Vec3& Up, Vec3* OutForward) {
  constexpr float kFacingEpsilonSq = 1e-8f;

  if (!OutForward) {
    return false;
  }

  const Vec3 Delta = TargetPos - FromPos;
  const Vec3 Tangential = Delta - Up * Delta.Dot(Up);
  if (Tangential.SquaredLength() <= kFacingEpsilonSq) {
    return false;
  }

  *OutForward = Tangential.Normalised();
  return true;
}

// cosine of the half-angle of the frontal arc an attacker must face a
// target within for an attack to land. 0.f = a 90 degree half-angle either
// side of Forward, i.e. the whole front hemisphere counts - tune (or turn
// into a damage curve instead of an all-or-nothing gate) once "units attack
// most effectively at the front" gets real balancing
constexpr float kFrontArcCosHalfAngle = 0.f;

// secondary check performed only at attack time, alongside (not instead of)
// RangeCacheComponent's membership check - a target can be a valid, in-range
// enemy without being in front of the attacker. a target on top of the
// attacker has no direction to be in front of, so it always passes
inline bool IsTargetWithinFrontArc(const Vec3& Forward, const Vec3& AttackerPos,
                                   const Vec3& TargetPos) {
  const Vec3 ToTarget = TargetPos - AttackerPos;
  if (ToTarget.SquaredLength() < 1e-8f) {
    return true;
  }
  return Forward.Dot(ToTarget.Normalised()) >= kFrontArcCosHalfAngle;
}

// transient - attached only while a path is being solved, removed once the
// search resolves (found or exhausted). see Pathfinder.h for the algorithm
struct PathRequestComponent {
  uint32_t GoalTile;
  AStarState Search;
  PathRequestComponent(uint32_t Goal, AStarState State)
      : GoalTile(Goal), Search(std::move(State)) {}
};

// same as PathRequestComponent but resolves into MovableComponent::PreviewPath
// instead of Path - kept as a distinct type so the WorldManager sweep driving
// it (AdvancePathPreviewRequests) can stay silent on PathStatus::Failed,
// unlike a real move request which reports PATH_DESTINATION_UNREACHABLE
struct PathPreviewRequestComponent {
  uint32_t GoalTile;
  AStarState Search;
  PathPreviewRequestComponent(uint32_t Goal, AStarState State)
      : GoalTile(Goal), Search(std::move(State)) {}
};

// entity has this to set restrictions on where it can exist
struct ExistableComponent {
  std::unordered_map<BiomeType, bool> ExistableBiomes;
  explicit ExistableComponent(const std::vector<BiomeType>& AllowedTypes) {
    for (int i = 0; i < static_cast<int>(BiomeType::Count); ++i) {
      ExistableBiomes[static_cast<BiomeType>(i)] = false;
    }
    for (BiomeType Type : AllowedTypes) {
      ExistableBiomes[Type] = true;
    }
  }
};
