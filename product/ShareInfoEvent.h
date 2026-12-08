// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <OGRE/Ogre.h>

#include <entt/entt.hpp>
#include <utility>  // NOLINT(build/include_order)
#include <vector>   // NOLINT(build/include_order)

#include "Biome.h"
#include "Tile.h"

// a click that landed on open ground. it carries no add-to-selection
// modifier because there is nothing for one to change any more: a click on
// the ground turns the selection to face that way and never clears it, so
// holding shift would mean the same thing as not holding it
struct NotifyRayResult {
  Ogre::Vector3f Pos;
  Ogre::Vector3f SurfaceNormal;
  BiomeType Biome;

  // the tile the ray hit, straight off the cast. the preview reads it to
  // tell whether the cursor has moved to another tile, which used to mean
  // asking GlobeInterface, and through it Ogre's scene node, from the
  // instance thread
  uint32_t TileID;

  NotifyRayResult(Ogre::Vector3f Position, Ogre::Vector3f SN, BiomeType BT,
                  uint32_t Tile = InvalidTileID)
      : Pos(Position), SurfaceNormal(SN), Biome(BT), TileID(Tile) {}
};

struct NotifyEntityResult {
  entt::entity Entity;

  // the add-to-selection modifier. on an entity it means "add this one to
  // what is already selected", and on one thats already selected it means
  // "take it back out again"
  bool Additive;

  // where the same ray met the ground behind the entity. an entity the
  // player cannot select is still a place on the map they clicked, so the
  // selection turns to look at it rather than the click doing nothing
  Ogre::Vector3f GroundPoint;
  bool HasGroundPoint;

  NotifyEntityResult(entt::entity Ent, bool Add = false,
                     Ogre::Vector3f Ground = Ogre::Vector3f(0.f, 0.f, 0.f),
                     bool GroundHit = false)
      : Entity(Ent),
        Additive(Add),
        GroundPoint(Ground),
        HasGroundPoint(GroundHit) {}
};

// everything a finished rubber band drag enclosed. ownership hasnt been
// checked yet - these are simply the entities that were inside the box, and
// each still has to go through the same TrySelectEntityEvent validation a
// clicked one does
struct NotifyBoxSelectResult {
  std::vector<entt::entity> Entities;
  bool Additive;

  NotifyBoxSelectResult(std::vector<entt::entity> Ents, bool Add)
      : Entities(std::move(Ents)), Additive(Add) {}
};

struct SelectEntitySuccessEvent {
  entt::entity Entity;
  SelectEntitySuccessEvent(entt::entity Ent) : Entity(Ent) {}
};
