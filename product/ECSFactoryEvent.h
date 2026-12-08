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

// a unit moved or appeared, so it and everything already in its range cache
// need their ranges checked again
struct NotifyConsequentialEntityStateChange {
  entt::entity Entity;
  explicit NotifyConsequentialEntityStateChange(entt::entity Ent)
      : Entity(Ent) {}
};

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

// a click on the map with units selected - turn this one to look at where the
// click landed. ownership is checked the same way a move is, so a player
// cannot spin somebody else's unit round
struct TryFaceEntityEvent {
  entt::entity Entity;
  Vec3 TargetPoint;
  Player* TryingPlayer;
  TryFaceEntityEvent(entt::entity Ent, Vec3 Point, Player* TPlayer)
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