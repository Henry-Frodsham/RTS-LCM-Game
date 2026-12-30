// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include <entt/entt.hpp>

#include "core/SimMath.h"
#include "sim/CityHousing.h"
#include "sim/UnitBanners.h"

// the events the simulation sends to the render side. they carry the
// simulation's own math (SimMath.h) and no renderer types, so the simulation
// can send them without depending on the renderer. events only the render
// side and the UI send stay in RenderEvent.h

// creating render objects for an ECS entity.
//
// nothing is sent back. the render side keeps what it makes in its own table
// under the owner's entity (RenderSystem::UnitObjects), and the world side
// refers to the unit by entity from then on. the render queue is first in
// first out, and everything about one unit is sent from the world thread, so
// a later event about the unit - a mesh to attach, a position, its death -
// is always handled after the creation it depends on.
//
// these used to answer with Ogre's pointers, which the world side wrote
// into components. before that they carried a std::reference_wrapper into
// EnTT's storage, which swap-and-pop removal could aim at another unit's
// component. holding no pointers on the world side ends both problems

// starts the unit's render objects, at Position. NodeName is a label for
// debugging only: nothing finds the unit by it, and two units may share one
struct CreateSceneNodeEvent {
  entt::entity Owner;
  std::string NodeName;
  Vec3 Position;
  CreateSceneNodeEvent(entt::entity O, std::string NodeN, Vec3 Pos)
      : Owner(O), NodeName(NodeN), Position(Pos) {}
};

// gives the owner's render objects a mesh to draw, loaded from MeshName's
// glTF file (MeshAsset.h) the first time any unit asks for it. EntityName is
// a label in the same way NodeName is
struct CreateUnitMeshEvent {
  entt::entity Owner;
  std::string EntityName;
  std::string MeshName;
  CreateUnitMeshEvent(entt::entity O, std::string EN, std::string MN)
      : Owner(O), EntityName(EN), MeshName(MN) {}
};

// everything below that acts on one unit's render objects names the unit by
// its entt::entity. the render side looks the objects up in its own table
// (RenderSystem::UnitObjects), so the world thread never holds, compares or
// dereferences a render object. an event for a unit the render side has no
// objects for - one destroyed earlier in the same frame, say - does nothing

// where a unit that walked in the tick under way ended it: its position and
// the surface normal it stands on, and the way it faces if it Turned. its
// mesh is stood on the normal and faces the way it last turned, and so does
// its facing arrow
struct UnitMotion {
  entt::entity Unit = entt::null;
  Vec3 Position;
  Vec3 Up;
  Vec3 Forward;
  bool Turned = false;
};

// every unit that walked in the tick, in one event: an army on the march
// would otherwise put several on the queue for each unit. the render side
// doesn't move a unit straight to its position: it draws it between the last
// two ticks' positions, see TickPositions
struct SyncUnitMotionEvent {
  std::vector<UnitMotion> Moves;
  explicit SyncUnitMotionEvent(std::vector<UnitMotion> Ms)
      : Moves(std::move(Ms)) {}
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

// hides a unit's mesh and banner while it waits inside a settlement, or shows
// them again
struct ChangeUnitVisibilityEvent {
  entt::entity Unit;
  bool Visible;
  ChangeUnitVisibilityEvent(entt::entity U, bool Vis) : Unit(U), Visible(Vis) {}
};

struct AddOwnerShipToEntEvent {
  entt::entity Unit;
  int OwnershipId;
  AddOwnerShipToEntEvent(entt::entity U, int Id) : Unit(U), OwnershipId(Id) {}
};

// one entry in the per-frame unit indicator snapshot. carries where the unit
// stands rather than any render object: the snapshot is built on the world
// thread and read on the main thread a frame later, and a node that has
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
  // how far above Position the bar stands: the top of the unit's pick shape,
  // where its banner stands too (UnitBanner::Lift), so the two stay in one
  // column on screen from any angle. 0 for a unit with no pick shape, whose
  // bar stands on the top of its mesh instead
  float Lift;
  // where the bar is pinned in world space. filled in on the render side,
  // from where the unit is drawn this frame (see
  // RenderSystem::PinUnitIndicators)
  Vec3 WorldAnchor;

  UnitIndicatorEntry(entt::entity U, Vec3 Pos, Vec3 SurfaceUp,
                     float Ratio, int Exclusive, float L = 0.f)
      : Unit(U),
        Position(Pos),
        Up(SurfaceUp),
        HealthRatio(Ratio),
        ExclusiveToPlayerID(Exclusive),
        Lift(L),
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

// every banner in the world (UnitBanners.h), replacing whatever the render
// side was holding. sent once per world tick, empty included, as the
// indicator snapshot is
struct SyncUnitBannersEvent {
  std::vector<UnitBanner> Banners;
  explicit SyncUnitBannersEvent(std::vector<UnitBanner> Bs)
      : Banners(std::move(Bs)) {}
};

// creates a unit's facing arrow: a solid extruded arrow protruding out of the
// side of the unit, built once in its own local space (pointing along local
// +Z, extruded along local +Y) and carried at a fixed offset from the unit,
// so it moves with it. It has volume rather than being a flat shape, so it
// keeps a silhouette from any viewing angle. The unit's render objects are
// looked up by Owner. WorldForward/WorldUp give its initial world orientation
// - see ComputeFacingOrientation in RenderSystem.cpp for why this can't just
// take the unit's orientation. Starts hidden - shown only while the unit is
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
// touch geometry - only the arrow's orientation, which is all that ever needs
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

// destroys everything the render side holds for a unit: its mesh and its
// facing arrow. the world side sends this
// whenever a unit leaves the registry. since it is sent from the same thread,
// on the same queue, as the unit's creation requests, it is always handled
// after them - so a unit that dies before its objects exist still has them
// made and then destroyed in turn, rather than left behind
struct DestroyUnitRenderObjectsEvent {
  entt::entity Unit;
  explicit DestroyUnitRenderObjectsEvent(entt::entity U) : Unit(U) {}
};

// a city's zone, as LayOutCity places it: the line round it, drawn faint
// red on its owner's viewport while the city is selected, and its houses,
// drawn in HouseMesh for everyone. replaces what the city had before. sent
// when the city is founded and whenever its zone grows
struct UpdateCityZoneEvent {
  entt::entity City;
  std::vector<GroundPoint> Outline;
  std::vector<GroundPoint> Houses;
  std::string HouseMesh;
  UpdateCityZoneEvent(entt::entity C, std::vector<GroundPoint> Line,
                      std::vector<GroundPoint> Places, std::string Mesh)
      : City(C),
        Outline(std::move(Line)),
        Houses(std::move(Places)),
        HouseMesh(std::move(Mesh)) {}
};

// the city or village a player is placing, as it would stand: Rings are
// loops round its zone, from its middle out to its edge, and Houses its
// houses, drawn in HouseMesh. drawn half transparent on that player's
// viewport only, coloured by whether it is Valid there, with Caption on a
// banner above it. replaces the one before, and with no Rings there is none
struct UpdateSettlementPreviewEvent {
  int OwnerID;
  bool Valid = false;
  std::vector<std::vector<GroundPoint>> Rings;
  std::vector<GroundPoint> Houses;
  std::string HouseMesh;
  std::string Caption;
  explicit UpdateSettlementPreviewEvent(int Owner) : OwnerID(Owner) {}
};

// roads laid for a player: each stretch as a line along the ground, drawn on
// that player's viewport only (RenderSystem::Roads), after every road drawn
// before. with Clear, they are all forgotten first: the game they were laid
// in is over
struct RoadsLaidEvent {
  std::vector<std::vector<GroundPoint>> Stretches;
  int OwnerID;
  bool Clear;
  RoadsLaidEvent(std::vector<std::vector<GroundPoint>> Lines, int Owner,
                 bool Forget = false)
      : Stretches(std::move(Lines)), OwnerID(Owner), Clear(Forget) {}
};

// draws (or hides) the hold-to-preview path line. Points are world-space,
// in walk order starting from the previewing unit's current position.
// OwnerID is the previewing player's id: each player has a line of their
// own (RenderSystem::PathPreviews), and a hide only hides theirs. it is also
// drawn on the previewing player's own viewport only (fs_owner_only), the
// same way a unit's selection colour is (see RenderSystem::AddOwnerShipToEnt).
// with Road, it is a road being placed, drawn as wide as one that is laid
struct UpdatePathPreviewEvent {
  std::vector<Vec3> Points;
  bool Visible;
  int OwnerID;
  bool Road;
  UpdatePathPreviewEvent(std::vector<Vec3> Pts, bool Vis, int Owner,
                         bool IsRoad = false)
      : Points(std::move(Pts)), Visible(Vis), OwnerID(Owner), Road(IsRoad) {}
};
