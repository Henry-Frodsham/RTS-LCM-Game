// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "Biome.h"

#include <entt/entt.hpp>
#include <string>  // NOLINT(build/include_order)
#include <unordered_map>  // NOLINT(build/include_order)
#include <unordered_set>  // NOLINT(build/include_order)
#include <utility>        // NOLINT(build/include_order)
#include <vector>         // NOLINT(build/include_order)

#include "Player.h"
#include "SimMath.h"

// commands asking the simulation for a new entity. each is sent once, from
// whichever thread placed it, and built whole by one handler on the world
// thread (ECSHelper::SpawnCity / SpawnUnit), so no tick ever sees an entity
// with only some of its components

// a city: an owned building that produces units
struct SpawnCityCommand {
  // labels for the render side's scene node and mesh entity, for debugging
  // only - nothing is looked up by them
  std::string NodeName;
  std::string MeshName;
  std::string EntityName;
  Vec3 InitialPosition;
  Vec3 SurfaceNormal;
  Player* GamePlayer;
  std::vector<BiomeType> AllowedBiomes;
  int UnitProdPerM;
  int PlayerId;
  SpawnCityCommand(std::string NodeN, std::string MeshN, std::string EntN,
                   Vec3 InitP, Vec3 Sn, Player* P,
                   std::vector<BiomeType> Biomes, int UPM, int Id)
      : NodeName(std::move(NodeN)),
        MeshName(std::move(MeshN)),
        EntityName(std::move(EntN)),
        InitialPosition(InitP),
        SurfaceNormal(Sn),
        GamePlayer(P),
        AllowedBiomes(std::move(Biomes)),
        UnitProdPerM(UPM),
        PlayerId(Id) {}
};

// a unit: owned, fights in melee, faces a direction and walks the globe
struct SpawnUnitCommand {
  std::string NodeName;
  std::string MeshName;
  std::string EntityName;
  Vec3 InitialPosition;
  Vec3 SurfaceNormal;
  Player* GamePlayer;
  std::vector<BiomeType> AllowedBiomes;
  float Health;
  float Radius;
  float Power;
  int PlayerId;
  float MoveSpeed;
  SpawnUnitCommand(std::string NodeN, std::string MeshN, std::string EntN,
                   Vec3 InitP, Vec3 Sn, Player* P,
                   std::vector<BiomeType> Biomes, float H, float R, float Pwr,
                   int Id, float MoveS)
      : NodeName(std::move(NodeN)),
        MeshName(std::move(MeshN)),
        EntityName(std::move(EntN)),
        InitialPosition(InitP),
        SurfaceNormal(Sn),
        GamePlayer(P),
        AllowedBiomes(std::move(Biomes)),
        Health(H),
        Radius(R),
        Power(Pwr),
        PlayerId(Id),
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

