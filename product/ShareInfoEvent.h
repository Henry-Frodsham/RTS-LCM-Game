// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <OGRE/Ogre.h>

#include <entt/entt.hpp>
#include <utility>  // NOLINT(build/include_order)
#include <vector>   // NOLINT(build/include_order)

#include "Biome.h"
#include "Tile.h"

// the ground under the cursor while the hold-to-preview gesture is held,
// found on the instance thread from its camera snapshot. a click or a box
// drag no longer comes this way: each goes to the simulation as a command
// (SelectAtCursorCommand, SelectInBoxCommand)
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
