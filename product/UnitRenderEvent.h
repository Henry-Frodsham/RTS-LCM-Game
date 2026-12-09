// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <entt/entt.hpp>

#include "SimMath.h"

// the events the simulation sends to the render side. they carry the
// simulation's own math (SimMath.h) and no Ogre types, so the simulation can
// send them without depending on the renderer; RenderSystem converts as it
// handles them. events only the render side and the UI send stay in
// RenderEvent.h

// creating render objects for an ECS entity.
//
// nothing is sent back. the render side keeps what it makes in its own table
// under the owner's entity (RenderSystem::UnitObjects), and the world side
// refers to the unit by entity from then on. the render queue is first in
// first out, and everything about one unit is sent from the world thread, so
// a later event about the unit - a mesh to attach, a position, its death -
// is always handled after the creation it depends on.
//
// these used to answer with the Ogre pointers, which the world side wrote
// into components. before that they carried a std::reference_wrapper into
// EnTT's storage, which swap-and-pop removal could aim at another unit's
// component. holding no pointers on the world side ends both problems

// creates the unit's scene node under the root at Position. NodeName is a
// label for debugging only: nothing finds the node by it, and if the name is
// already taken the node is made without one rather than shared
struct CreateSceneNodeEvent {
  entt::entity Owner;
  std::string NodeName;
  Vec3 Position;
  CreateSceneNodeEvent(entt::entity O, std::string NodeN, Vec3 Pos)
      : Owner(O), NodeName(NodeN), Position(Pos) {}
};

// creates an Ogre::Entity and attaches it to the owner's scene node.
// EntityName is a label in the same way NodeName is
struct CreateOgreEntityEvent {
  entt::entity Owner;
  std::string EntityName;
  std::string MeshName;
  uint32_t QueryFlags;
  CreateOgreEntityEvent(entt::entity O, std::string EN, std::string MN,
                        uint32_t Flags)
      : Owner(O), EntityName(EN), MeshName(MN), QueryFlags(Flags) {}
};

// everything below that acts on one unit's render objects names the unit by
// its entt::entity. the render side looks the objects up in its own table
// (RenderSystem::UnitObjects), so the world thread never holds, compares or
// dereferences a render object. an event for a unit the render side has no
// objects for - one destroyed earlier in the same frame, say - does nothing

// where the unit stands as of the tick under way. the render side doesn't move
// the node straight there: it draws the unit between the last two ticks'
// positions, see TickPositions
struct SetEntPositionEvent {
  entt::entity Unit;
  Vec3 Vec;
  SetEntPositionEvent(entt::entity U, Vec3 P) : Unit(U), Vec(P) {}
};

// sent by WorldManager::Step after every tick, behind everything the tick
// sent, so the render side knows the positions it has been given are that
// tick's. it carries nothing: the render queue's order is all it needs
struct SimTickEndedEvent {};

struct RotateEntToSurfaceNormalEvent {
  entt::entity Unit;
  Vec3 SurfaceNormal;
  RotateEntToSurfaceNormalEvent(entt::entity U, Vec3 Normal)
      : Unit(U), SurfaceNormal(Normal) {}
};

struct ChangeEntMaterialEvent {
  entt::entity Unit;
  std::string MatName;
  ChangeEntMaterialEvent(entt::entity U, std::string Material)
      : Unit(U), MatName(Material) {}
};

struct AddOwnerShipToEntEvent {
  entt::entity Unit;
  int OwnershipId;
  AddOwnerShipToEntEvent(entt::entity U, int Id) : Unit(U), OwnershipId(Id) {}
};

// one entry in the per-frame unit indicator snapshot. carries where the unit
// stands rather than any render object: the snapshot is built on the world
// thread and read on the render thread a frame later, and a node that has
// been destroyed in between would be a dangling pointer where a stale
// position is merely a stale position
struct UnitIndicatorEntry {
  // whose bar this is. the render side uses it to measure the unit's mesh
  entt::entity Unit;
  // where the unit stands, and the surface normal it stands on
  Vec3 Position;
  Vec3 Up;
  // 0-1, full precision. the old billboard bar was quantised to deciles to
  // keep one render event per unit per damage tick off the queue; the whole
  // snapshot is a single event now, so there is nothing left to throttle
  float HealthRatio;
  // 0 means every viewport shows this bar - a unit in combat is public
  // information. otherwise the one player whose selection is holding it open
  int ExclusiveToPlayerID;
  // where the bar is pinned - the top of the unit's mesh in world space.
  // filled in on the render side, which is the side that knows how tall the
  // mesh is (see RenderSystem::SyncUnitIndicators)
  Vec3 WorldAnchor;

  UnitIndicatorEntry(entt::entity U, Vec3 Pos, Vec3 SurfaceUp,
                     float Ratio, int Exclusive)
      : Unit(U),
        Position(Pos),
        Up(SurfaceUp),
        HealthRatio(Ratio),
        ExclusiveToPlayerID(Exclusive),
        WorldAnchor(Pos) {}
};

// the complete set of units that should be showing a health bar this frame,
// replacing whatever the render side was holding. sent once per world tick
// rather than one event per unit, and sent even when empty - an empty
// snapshot is how the last bar on screen gets taken off it
struct SyncUnitIndicatorsEvent {
  std::vector<UnitIndicatorEntry> Entries;
  explicit SyncUnitIndicatorsEvent(std::vector<UnitIndicatorEntry> Es)
      : Entries(std::move(Es)) {}
};

// creates a unit's facing arrow: a solid extruded arrow protruding out of the
// side of the unit, built once in the node's own local space (pointing along
// local +Z, extruded along local +Y) and parented to the unit's node so it
// inherits position for free. It has volume rather than being a flat shape,
// so it keeps a silhouette from any viewing angle. Handled directly by
// RenderSystem, same as the path preview ribbon, since like that ribbon it's
// a ManualObject rather than a billboard. The unit's scene node and mesh are
// looked up by Owner. WorldForward/WorldUp give its initial world orientation
// - see RenderSystem::ComputeFacingOrientation for why this can't just inherit
// the parent node's orientation. Starts hidden - shown only while the unit is
// selected or has recently been damaged (see ChangeFacingArrowVisibilityEvent).
struct CreateFacingArrowEvent {
  entt::entity Owner;
  int OwnerID;
  Vec3 WorldForward;
  Vec3 WorldUp;
  CreateFacingArrowEvent(entt::entity OwnerEntity, int OwnerPlayerID,
                         Vec3 Forward, Vec3 Up)
      : Owner(OwnerEntity),
        OwnerID(OwnerPlayerID),
        WorldForward(Forward),
        WorldUp(Up) {}
};

// re-orients a unit's facing arrow to point along WorldForward, staying
// flush against the tangent plane of WorldUp (the surface normal). doesn't
// touch geometry - only the node's orientation, which is all that ever needs
// to change as a unit turns
struct UpdateFacingArrowOrientationEvent {
  entt::entity Unit;
  Vec3 WorldForward;
  Vec3 WorldUp;
  UpdateFacingArrowOrientationEvent(entt::entity U, Vec3 Forward,
                                    Vec3 Up)
      : Unit(U), WorldForward(Forward), WorldUp(Up) {}
};

struct ChangeFacingArrowVisibilityEvent {
  entt::entity Unit;
  bool Visible;
  ChangeFacingArrowVisibilityEvent(entt::entity U, bool Vis)
      : Unit(U), Visible(Vis) {}
};

// destroys everything the render side holds for a unit: its scene node, and
// with it the mesh and facing arrow attached to it. the world side sends this
// whenever a unit leaves the registry. since it is sent from the same thread,
// on the same queue, as the unit's creation requests, it is always handled
// after them - so a unit that dies before its objects exist still has them
// made and then destroyed in turn, rather than left behind
struct DestroyUnitRenderObjectsEvent {
  entt::entity Unit;
  explicit DestroyUnitRenderObjectsEvent(entt::entity U) : Unit(U) {}
};

// draws (or hides) the hold-to-preview path line. Points are world-space,
// in walk order starting from the previewing unit's current position.
// OwnerID is the previewing player's id: each player has a line of their
// own (RenderSystem::PathPreviewLines), and a hide only hides theirs.
// PATH_PREVIEW.material also reads it against viewingPlayerID to discard the
// line on every other viewport, same mechanism as RED_UNIT/WHITE (see
// RenderSystem::AddOwnerShipToEnt)
struct UpdatePathPreviewEvent {
  std::vector<Vec3> Points;
  bool Visible;
  int OwnerID;
  UpdatePathPreviewEvent(std::vector<Vec3> Pts, bool Vis, int Owner)
      : Points(std::move(Pts)), Visible(Vis), OwnerID(Owner) {}
};
