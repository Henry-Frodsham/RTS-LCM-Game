// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <OGRE/Ogre.h>
#include "Biome.h"

#include <entt/entt.hpp>
#include <string>  // NOLINT(build/include_order)
#include <unordered_map>  // NOLINT(build/include_order)
#include <unordered_set>  // NOLINT(build/include_order)
#include <utility>        // NOLINT(build/include_order)

#include "Player.h"

// these events are for convenience only and dont provide an architectural
// benefit they are simply blueprints to create simple entities quickly

// full initial entity creation, without an attached mesh
// an entity of this type has no observable behaviour by itself
// creates an ogre::scenenode
struct CreateBasicWorldEntityEvent {
  // the name of the ogre::sceneNode this entity will be attached to / create
  std::string NodeName;
  Ogre::Vector3 InitialPosition;
  CreateBasicWorldEntityEvent(std::string NodeN, Ogre::Vector3 InitP)
      : NodeName(NodeN), InitialPosition(InitP) {}
};
// full creation of an observable entity
// creates an ogre::entity with an attached mesh
// this event is an extension upon a BasicWorldEntity, so contains all behaviour
// from CreateBasicWorldEntityEvent
struct CreateMeshWorldEntityEvent {
  std::string NodeName;
  Ogre::Vector3 InitialPosition;
  std::string MeshName;
  std::string EntityName;
  CreateMeshWorldEntityEvent(std::string NodeN, std::string MeshN,
                             std::string EntN, Ogre::Vector3 InitP)
      : NodeName(NodeN),
        MeshName(MeshN),
        EntityName(EntN),
        InitialPosition(InitP) {}
};

struct CreateGameObjectEvent {
  std::string NodeName;
  Ogre::Vector3 InitialPosition;
  Ogre::Vector3f SurfaceNormal;
  std::string MeshName;
  std::string EntityName;
  Player* GamePlayer;
  int PlayerId;
  CreateGameObjectEvent(std::string NodeN, std::string MeshN, std::string EntN,
                        Ogre::Vector3 InitP, Ogre::Vector3f Sn, Player* P,
                        int Id)
      : NodeName(NodeN),
        MeshName(MeshN),
        EntityName(EntN),
        InitialPosition(InitP),
        GamePlayer(P),
        PlayerId(Id),
        SurfaceNormal(Sn) {}
};

struct CreateUnitProducingGameObjectEvent {
  std::string NodeName;
  Ogre::Vector3 InitialPosition;
  Ogre::Vector3f SurfaceNormal;
  std::string MeshName;
  std::string EntityName;

  Player* GamePlayer;

  std::vector<BiomeType> AllowedBiomes;

  int UnitProdPerM;
  int PlayerId;
  CreateUnitProducingGameObjectEvent(std::string NodeN, std::string MeshN,
                                     std::string EntN, Ogre::Vector3 InitP,
                                     Ogre::Vector3f Sn, Player* P,
                                     std::vector<BiomeType> Biomes,
                                     int UPM, int Id)
      : NodeName(NodeN),
        MeshName(MeshN),
        EntityName(EntN),
        InitialPosition(InitP),
        GamePlayer(P),
        AllowedBiomes(Biomes),
        UnitProdPerM(UPM),
        PlayerId(Id),
        SurfaceNormal(Sn) {}
};
struct CreateAttackingEntityEvent {
  std::string NodeName;
  Ogre::Vector3 InitialPosition;
  Ogre::Vector3f SurfaceNormal;
  std::string MeshName;
  std::string EntityName;
  
  Player* GamePlayer;
  std::vector<BiomeType> AllowedBiomes;
  float Health;
  float Radius;
  float Power;
  int PlayerId;
  float MoveSpeed;
  CreateAttackingEntityEvent(std::string NodeN, std::string MeshN,
                             std::string EntN, Ogre::Vector3 InitP,
                             Ogre::Vector3f Sn, Player* P,
                             std::vector<BiomeType> Biomes,
                             float H, float R, float Pwr, int Id,
                             float MoveS)
      : NodeName(NodeN),
        MeshName(MeshN),
        EntityName(EntN),
        InitialPosition(InitP),
        GamePlayer(P),
        AllowedBiomes(Biomes),
        Health(H),
        Radius(R),
        Power(Pwr),
        PlayerId(Id),
        SurfaceNormal(Sn),
        MoveSpeed(MoveS) {}
};


// the answer to a RevalEntityRangeEvent: every unit within range of Unit
struct EntitiesInRangeUpdateEvent {
  entt::entity Unit;
  std::unordered_set<entt::entity> EntitiesInRange;
  EntitiesInRangeUpdateEvent(entt::entity U,
                             std::unordered_set<entt::entity> EInRange)
      : Unit(U), EntitiesInRange(std::move(EInRange)) {}
};

