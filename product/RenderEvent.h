// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <OGRE/Ogre.h>

#include <functional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <unordered_set>
#include <entt/entt.hpp>

#include "CommonGameObjectComponents.h"

// only used here as a pointer type - previously relied on whichever
// translation unit happened to #include "ViewPortController.h" before this
// file (e.g. via OverlayEvent.h), which broke as soon as a header pulling
// in RenderEvent.h first was added ahead of that in RenderSystem.h
class ViewPortController;

// common events issued to render system
// self explanatory
// e.g ScaleEntityEvent - Scales an entity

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
  Ogre::Vector3 Position;
  CreateSceneNodeEvent(entt::entity O, std::string NodeN, Ogre::Vector3 Pos)
      : Owner(O), NodeName(NodeN), Position(Pos) {}
};

// creates an Ogre::Entity and attaches it to the owner's scene node.
// EntityName is a label in the same way NodeName is
struct CreateOgreEntityEvent {
  entt::entity Owner;
  std::string EntityName;
  std::string MeshName;
  Ogre::uint32 QueryFlags;
  CreateOgreEntityEvent(entt::entity O, std::string EN, std::string MN,
                        Ogre::uint32 Flags)
      : Owner(O), EntityName(EN), MeshName(MN), QueryFlags(Flags) {}
};

struct ScaleEntityEvent {
  std::string EntName;
  float NewScale;
  ScaleEntityEvent(std::string EntN, float NewS)
      : EntName(EntN), NewScale(NewS) {}
};

// everything below that acts on one unit's render objects names the unit by
// its entt::entity. the render side looks the objects up in its own table
// (RenderSystem::UnitObjects), so the world thread never holds, compares or
// dereferences an Ogre pointer. an event for a unit the render side has no
// objects for - one destroyed earlier in the same frame, say - does nothing

struct SetEntPositionEvent {
  entt::entity Unit;
  Ogre::Vector3f Vec;
  SetEntPositionEvent(entt::entity U, Ogre::Vector3f P) : Unit(U), Vec(P) {}
};

struct RotateEntToSurfaceNormalEvent {
  entt::entity Unit;
  Ogre::Vector3f SurfaceNormal;
  RotateEntToSurfaceNormalEvent(entt::entity U, Ogre::Vector3f Normal)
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
// stands rather than anything of Ogre's: the snapshot is built on the world
// thread and read on the render thread a frame later, and a node that has
// been destroyed in between would be a dangling pointer where a stale
// position is merely a stale position
struct UnitIndicatorEntry {
  // whose bar this is. the render side uses it to measure the unit's mesh
  entt::entity Unit;
  // where the unit stands, and the surface normal it stands on
  Ogre::Vector3 Position;
  Ogre::Vector3 Up;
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
  Ogre::Vector3 WorldAnchor;

  UnitIndicatorEntry(entt::entity U, Ogre::Vector3 Pos, Ogre::Vector3 SurfaceUp,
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
  Ogre::Vector3f WorldForward;
  Ogre::Vector3f WorldUp;
  CreateFacingArrowEvent(entt::entity OwnerEntity, int OwnerPlayerID,
                         Ogre::Vector3f Forward, Ogre::Vector3f Up)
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
  Ogre::Vector3f WorldForward;
  Ogre::Vector3f WorldUp;
  UpdateFacingArrowOrientationEvent(entt::entity U, Ogre::Vector3f Forward,
                                    Ogre::Vector3f Up)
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

// asks which units are within GeneralRange of Unit. answered with an
// EntitiesInRangeUpdateEvent on CallBackQueue
struct RevalEntityRangeEvent {
  entt::entity Unit;
  EventQueue* CallBackQueue;
  float GeneralRange;
  RevalEntityRangeEvent(entt::entity U, EventQueue* CBQ, float GR)
      : Unit(U), CallBackQueue(CBQ), GeneralRange(GR) {}
};

struct ChangeCameraOrbitAngleEvent {
  ViewPortController* ViewportToControl;
  Ogre::Vector2f RelativeMotion;
  ChangeCameraOrbitAngleEvent(Ogre::Vector2f RelMotion, ViewPortController* VPC)
      : RelativeMotion(RelMotion), ViewportToControl(VPC) {}
};

struct ChangeCameraOrbitDepthEvent {
  ViewPortController* ViewportToControl;
  float WheelDelta;
  ChangeCameraOrbitDepthEvent(float WheelY, ViewPortController* VPC)
      : WheelDelta(WheelY), ViewportToControl(VPC) {}
};

// draws (or hides) the hold-to-preview path line. Points are world-space,
// in walk order starting from the previewing unit's current position.
// OwnerID is the previewing player's id - PATH_PREVIEW.material reads it
// against viewingPlayerID to discard the line on every other viewport, same
// mechanism as RED_UNIT/WHITE (see RenderSystem::AddOwnerShipToEnt).
// unused when Visible is false, so hide calls can omit it
struct UpdatePathPreviewEvent {
  std::vector<Ogre::Vector3f> Points;
  bool Visible;
  int OwnerID;
  UpdatePathPreviewEvent(std::vector<Ogre::Vector3f> Pts, bool Vis,
                         int Owner = -1)
      : Points(std::move(Pts)), Visible(Vis), OwnerID(Owner) {}
};
