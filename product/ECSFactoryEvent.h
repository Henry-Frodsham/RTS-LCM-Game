// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <Ogre/Ogre.h>
#include <entt/entity/fwd.hpp>  
#include <functional>           
#include <utility>              
#include <entt/entt.hpp>
#include <memory>  // NOLINT(build/include_order)
#include <string>  // NOLINT(build/include_order)
#include "Biome.h"

#include "Player.h"
// an event solely used to create a new registry entry
// since an entity could exist without an ogre component its neccessary that is
// standalone example usage: SomeQueue.enqueue(CreateEntityEvent(ERef, "myNode",
// Ogre::Vector3(0.f,0.f,0.f)) then
// -> SomeHandler(CreateEntityEvent Event)...
struct CreateEntityEvent {
  // reference counted ownership of CreatedEntity
  // this event and any local variables storing this entity will be destroyed
  // so its neccessary that it persists in the heap until subsequent events
  // (storing this shared ptr) are also destroyed
  std::shared_ptr<entt::entity> CreatedEntity;

  explicit CreateEntityEvent(std::shared_ptr<entt::entity> ent)
      : CreatedEntity(ent) {}
};

// an event used to add an ogre component to a prexisting entity
// example usage:
// SomeQueue.enqueue(AddOgreComponentEvent(ERef, "myNode",
// Ogre::Vector3(0.f,0.f,0.f)) then
// -> SomeHandler(AddOgreComponentEvent Event)
struct AddOgreComponentEvent {
  std::shared_ptr<entt::entity> Entity;
  std::string NodeName;
  Ogre::Vector3 InitialPosition;
  AddOgreComponentEvent(std::shared_ptr<entt::entity> ent, std::string NodeN,
                        Ogre::Vector3 InitP)
      : Entity(ent), NodeName(NodeN), InitialPosition(InitP) {}
};

// an event used to add a mesh component to a preexisting entity
//  example usage:
//  SomeQueue.enqueue(AddMeshComponentEvent(ERef, "myNode",
//  Ogre::Vector3(0.f,0.f,0.f)) then
//  -> SomeHandler(AddMeshComponentEvent Event)
struct AddMeshComponentEvent {
  std::shared_ptr<entt::entity> Entity;
  std::string MeshName;
  std::string EntityName;

  AddMeshComponentEvent(std::shared_ptr<entt::entity> ent, std::string MeshN,
                        std::string EntN)
      : Entity(ent), MeshName(MeshN), EntityName(EntN) {}
};

// event to add an ownership comp to entity
struct AddOwnerShipComponentEvent {
  std::shared_ptr<entt::entity> Entity;
  int PlayerID;
  Player* GamePlayer;
  AddOwnerShipComponentEvent(std::shared_ptr<entt::entity> Ent, int Id,
                             Player* P)
      : Entity(Ent), PlayerID(Id), GamePlayer(P) {}
};

// event to add a unit comp to entity
struct AddUnitProductionEvent {
  std::shared_ptr<entt::entity> Entity;
  int ProdPerM;
  AddUnitProductionEvent(std::shared_ptr<entt::entity> Ent, int PPM)
      : Entity(Ent), ProdPerM(PPM) {}
};
// event to add a health comp to entity
struct AddHealthEvent {
  std::shared_ptr<entt::entity> Entity;
  float Health;
  AddHealthEvent(std::shared_ptr<entt::entity> Ent, float H)
      : Entity(Ent), Health(H) {}
};
// event to add a transform comp to entity: where it stands and the surface
// normal it stands on. applied straight away on the world side, so a unit
// has a position from its first tick rather than once the render side has
// made its scene node
struct AddTransformComponentEvent {
  std::shared_ptr<entt::entity> Entity;
  Ogre::Vector3 Position;
  Ogre::Vector3f SurfaceNormal;
  AddTransformComponentEvent(std::shared_ptr<entt::entity> Ent,
                             Ogre::Vector3 Pos, Ogre::Vector3f Sn)
      : Entity(Ent), Position(Pos), SurfaceNormal(Sn) {}
};
// event to add a facing comp to entity. Forward starts as an arbitrary
// tangent of SurfaceNormal, since a freshly placed unit has no movement
// history yet to derive a real direction from
struct AddFacingComponentEvent {
  std::shared_ptr<entt::entity> Entity;
  Ogre::Vector3f SurfaceNormal;
  AddFacingComponentEvent(std::shared_ptr<entt::entity> Ent,
                          Ogre::Vector3f Sn)
      : Entity(Ent), SurfaceNormal(Sn) {}
};
// event to add a facing-arrow render comp to entity. must run after the
// entity's OgreComponent/MeshComponent/FacingComponent all exist - see
// ECSHelper::CreateAndAddFacingArrowComponent for the retry pattern
struct AddFacingArrowComponentEvent {
  std::shared_ptr<entt::entity> Entity;
  explicit AddFacingArrowComponentEvent(std::shared_ptr<entt::entity> Ent)
      : Entity(Ent) {}
};
// event to add an attack comp to entity
struct AddMeleeAttackEvent {
  std::shared_ptr<entt::entity> Entity;
  float Damage;
  AddMeleeAttackEvent(std::shared_ptr<entt::entity> Ent, float D)
      : Entity(Ent), Damage(D) {}
};
// event to change an entities visibility, foreign to render system
struct ChangeEntityVisibilityEvent {
  bool Visible;
  std::string NodeName;
  ChangeEntityVisibilityEvent(std::string ent, bool Vis)
      : NodeName(ent), Visible(Vis) {}
};


// orientate an entity to surface normal event, so it sits flat
struct OrientateEntityEvent {
  std::shared_ptr<entt::entity> Entity;
  Ogre::Vector3f SurfaceNormal;
  explicit OrientateEntityEvent(
      std::shared_ptr<entt::entity> Ent,
      Ogre::Vector3f Sn)  // NOLINT(whitespace/line_length)
      : Entity(Ent), SurfaceNormal(Sn) {}
};

struct AddRangeComponentEvent {
  std::shared_ptr<entt::entity> Entity;
  float Range;
  AddRangeComponentEvent(std::shared_ptr<entt::entity> Ent, float R)
      : Entity(Ent), Range(R) {}
};

struct AddExistableComponentEvent {
  std::shared_ptr<entt::entity> Entity;
  std::vector<BiomeType> ExistableBiomes;
  AddExistableComponentEvent(std::shared_ptr<entt::entity> Ent,
                             std::vector<BiomeType> Biomes)
      : Entity(Ent), ExistableBiomes(Biomes) {}
};

struct AddMovableComponentEvent {
  std::shared_ptr<entt::entity> Entity;
  std::vector<BiomeType> MovableBiomes;
  float MoveSpeed;
  AddMovableComponentEvent(std::shared_ptr<entt::entity> Ent,
                             std::vector<BiomeType> Biomes, float Speed)
      : Entity(Ent), MovableBiomes(Biomes), MoveSpeed(Speed) {}
};

struct NotifyConsequentialEntityStateChange {
  Ogre::Entity* Entity;
  NotifyConsequentialEntityStateChange(Ogre::Entity* Ent) : Entity(Ent) {}
};

struct TryMoveEntityEvent {
  entt::entity Entity;
  Ogre::Vector3f Position;
  Ogre::Vector3f SurfaceNormal;
  BiomeType SelectedBiome;
  Player* TryingPlayer;
  TryMoveEntityEvent(entt::entity Ent, Ogre::Vector3f Pos, Ogre::Vector3f SN, BiomeType BT,Player* TPlayer)
      : Entity(Ent),
        Position(Pos),
        SurfaceNormal(SN),
        SelectedBiome(BT),
        TryingPlayer(TPlayer) {}
};

// a click on the map with units selected - turn this one to look at where the
// click landed. ownership is checked the same way a move is, so a player
// cannot spin somebody else's unit round
struct TryFaceEntityEvent {
  entt::entity Entity;
  Ogre::Vector3f TargetPoint;
  Player* TryingPlayer;
  TryFaceEntityEvent(entt::entity Ent, Ogre::Vector3f Point, Player* TPlayer)
      : Entity(Ent), TargetPoint(Point), TryingPlayer(TPlayer) {}
};

struct TrySelectEntityEvent {
  using CallbackFn = std::function<void(entt::entity)>;

  entt::entity Entity;
  Player* TryingPlayer;
  CallbackFn Callback;

  TrySelectEntityEvent(entt::entity Ent, Player* Plr, CallbackFn Cb)
      : Entity(Ent), TryingPlayer(Plr), Callback(std::move(Cb)) {}

  void Respond() const {
    if (Callback) Callback(Entity);
  }
};

struct TryUnselectEntityEvent {
  entt::entity Entity;
  TryUnselectEntityEvent(entt::entity Ent) : Entity(Ent) {}
};

struct TryDestroyEntityEvent {
  entt::entity Entity;
  TryDestroyEntityEvent(entt::entity Ent) : Entity(Ent) {}
};

// issued every time a hold-to-preview drag's hovered tile changes
struct RequestPathPreviewEvent {
  entt::entity Entity;
  Ogre::Vector3f Position;
  BiomeType SelectedBiome;
  Player* TryingPlayer;
  RequestPathPreviewEvent(entt::entity Ent, Ogre::Vector3f Pos, BiomeType BT,
                          Player* TPlayer)
      : Entity(Ent), Position(Pos), SelectedBiome(BT), TryingPlayer(TPlayer) {}
};

// issued when the hold-to-preview drag is released, committing whatever was
// last previewed
struct CommitPathPreviewEvent {
  CommitPathPreviewEvent() {}
};