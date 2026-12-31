// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <cstdint>

#include "engine/core/SimMath.h"

// who owns the entity, by player id. the simulation only ever names a player
// by id: what it tells a player goes into a per-player result on ECSHelper,
// never through a pointer to their Player
struct OwnershipComponent {
  int PlayerID;
  explicit OwnershipComponent(int Id) : PlayerID(Id) {}
};

// present while a player has this entity selected. the selection is the
// simulation's: ECSHelper adds and removes this for the select commands
// (WorldEvent.h), and the instance only mirrors what it is told back (see
// SelectionResult and UnitSelection). it used to be the other way round, with
// the instance holding the set and this a copy for the indicators to read
//
// PlayerID rather than a bare tag because a bar held open by a selection is
// private to the player who made it, unlike one held open by damage
struct SelectedComponent {
  int PlayerID;

  // when it was selected, counted per simulation. a player's selection is
  // reported oldest first, so the unit that leads the group (the one the
  // path preview is drawn from) doesn't change as others are added
  uint64_t Order;

  explicit SelectedComponent(int Id, uint64_t InOrder = 0)
      : PlayerID(Id), Order(InOrder) {}
};

// its owner may destroy it from the interaction wheel. the wheel only offers
// to destroy a selection with one of these in it, and the simulation only
// destroys, on a player's order, an entity that has one
// (ECSHelper::TryDestroyEntity). death in combat doesn't ask
struct DestroyableComponent {};

// what a click can land on: an upright cylinder standing on the entity's
// position along its TransformComponent::Up. the simulation tests the
// cursor's ray against this (UnitPicking.h); it used to be an Ogre scene
// query against the mesh's bounding box on the render thread.
//
// a cylinder rather than the mesh's box, so a pick doesn't depend on which
// way the mesh happens to be turned about its up axis
//
// a city also has the ground of its zone, a second cylinder of ZoneRadius
// about ZoneMiddle, which may be off the city's own position (FitZone). none
// while ZoneRadius is 0
struct SelectableComponent {
  float Radius;
  float Height;
  Vec3 ZoneMiddle;
  float ZoneRadius = 0.f;
  SelectableComponent(float R, float H) : Radius(R), Height(H) {}
};
