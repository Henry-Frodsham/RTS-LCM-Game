// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <entt/entt.hpp>

#include "sim/Biome.h"
#include "core/SimMath.h"

// orders a player gives their own units. like every command they come from
// outside the simulation, so each names the player by id and the simulation
// checks the entity belongs to them before acting

// walk Entity to the tile under Position. ECSHelper::MoveUnit starts the
// path search; the walk itself happens tick by tick in WorldManager
struct MoveUnitCommand {
  entt::entity Entity;
  Vec3 Position;
  Vec3 SurfaceNormal;
  BiomeType SelectedBiome;
  int PlayerId;
  MoveUnitCommand(entt::entity Ent, Vec3 Pos, Vec3 SN, BiomeType BT, int Id)
      : Entity(Ent),
        Position(Pos),
        SurfaceNormal(SN),
        SelectedBiome(BT),
        PlayerId(Id) {}
};

// destroy one of the player's own entities
struct DestroyEntityCommand {
  entt::entity Entity;
  int PlayerId;
  DestroyEntityCommand(entt::entity Ent, int Id) : Entity(Ent), PlayerId(Id) {}
};

// show the route Entity would take to the tile under Position. sent every
// time a hold-to-preview drag's hovered tile changes
struct PreviewPathCommand {
  entt::entity Entity;
  Vec3 Position;
  BiomeType SelectedBiome;
  int PlayerId;
  PreviewPathCommand(entt::entity Ent, Vec3 Pos, BiomeType BT, int Id)
      : Entity(Ent), Position(Pos), SelectedBiome(BT), PlayerId(Id) {}
};
