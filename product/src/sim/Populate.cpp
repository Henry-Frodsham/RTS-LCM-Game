// Copyright (c) 2026 Henry Frodsham
#include "sim/Populate.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "core/FuzzRandom.h"
#include "sim/ECSHelper.h"
#include "sim/Globe.h"
#include "sim/SimCommand.h"

int QueuePopulation(WorldManager* World, int PlayerId,
                    const std::string& Blueprint, int Count, uint64_t Seed) {
  ECSHelper& Helper = *World->CompFactory;
  const Globe* Surface = Helper.CurrentGlobe();
  const EntityBlueprint* Found = Helper.GetCatalogue().Find(Blueprint);
  if (Surface == nullptr || Found == nullptr || Surface->GetTileCount() == 0) {
    return 0;
  }
  FuzzRandom Random(Seed);
  int Queued = 0;
  // a globe may have little of the biome: give up after a fair look
  for (int Try = 0; Queued < Count && Try < Count * 50; ++Try) {
    const uint32_t Tile = Random.Roll(Surface->GetTileCount());
    const BiomeType Biome = Surface->GetTile(Tile).GetBiome();
    if (std::find(Found->Biomes.begin(), Found->Biomes.end(), Biome) ==
        Found->Biomes.end()) {
      continue;
    }
    const Vec3 At =
        Surface->GetCenter() + Surface->GetTileSurfacePosition(Tile);
    const Vec3 Up = Surface->GetTileSurfaceNormal(Tile);
    if (Found->Archetype == EntityArchetype::Unit) {
      // no city is selected to train it, and none is paid
      SpawnUnitCommand Unit("populate", Found->Mesh, "populate", At, Up,
                            Found->Biomes, Found->Health, Found->Range,
                            Found->Power, PlayerId, Found->Speed);
      Unit.Destroyable = Found->Destroyable;
      Unit.PickRadius = Found->PickRadius;
      Unit.PickHeight = Found->PickHeight;
      Unit.Banner = Found->Banner;
      Helper.CommandQueue->Enqueue(std::move(Unit));
    } else {
      Helper.CommandQueue->Enqueue(SpawnBlueprintCommand(
          Blueprint, "populate", "populate", At, Up, Biome, PlayerId));
    }
    ++Queued;
  }
  return Queued;
}
