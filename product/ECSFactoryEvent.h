// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <entt/entity/fwd.hpp>  
#include <functional>           
#include <utility>              
#include <entt/entt.hpp>
#include <string>  // NOLINT(build/include_order)
#include <vector>  // NOLINT(build/include_order)
#include "Biome.h"

#include "Player.h"
#include "SimMath.h"

struct TryMoveEntityEvent {
  entt::entity Entity;
  Vec3 Position;
  Vec3 SurfaceNormal;
  BiomeType SelectedBiome;
  Player* TryingPlayer;
  TryMoveEntityEvent(entt::entity Ent, Vec3 Pos, Vec3 SN, BiomeType BT,
                     Player* TPlayer)
      : Entity(Ent),
        Position(Pos),
        SurfaceNormal(SN),
        SelectedBiome(BT),
        TryingPlayer(TPlayer) {}
};

// a player's order to destroy one of their own entities. the simulation
// checks the entity belongs to PlayerId before acting, since the order comes
// from outside it like any other command
struct TryDestroyEntityEvent {
  entt::entity Entity;
  int PlayerId;
  TryDestroyEntityEvent(entt::entity Ent, int Id)
      : Entity(Ent), PlayerId(Id) {}
};

// issued every time a hold-to-preview drag's hovered tile changes
struct RequestPathPreviewEvent {
  entt::entity Entity;
  Vec3 Position;
  BiomeType SelectedBiome;
  Player* TryingPlayer;
  RequestPathPreviewEvent(entt::entity Ent, Vec3 Pos, BiomeType BT,
                          Player* TPlayer)
      : Entity(Ent), Position(Pos), SelectedBiome(BT), TryingPlayer(TPlayer) {}
};

// issued when the hold-to-preview drag is released, committing whatever was
// last previewed
struct CommitPathPreviewEvent {
  CommitPathPreviewEvent() {}
};