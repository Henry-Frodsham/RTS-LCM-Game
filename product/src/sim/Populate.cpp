// Copyright (c) 2026 Henry Frodsham
#include "sim/Populate.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>
#include <vector>

#include "engine/core/DetMath.h"
#include "engine/core/FuzzRandom.h"
#include "sim/CityComponents.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/ECSHelper.h"
#include "sim/Globe.h"
#include "sim/Pathfinder.h"
#include "sim/SimCommand.h"
#include "sim/TransformComponent.h"
#include "sim/TraversalComponents.h"

int QueuePopulation(WorldManager* World, int PlayerId,
                    const std::string& Blueprint, int Count, uint64_t Seed,
                    float ClusterDegrees) {
  ECSHelper& Helper = *World->CompFactory;
  const Globe* Surface = Helper.CurrentGlobe();
  const EntityBlueprint* Found = Helper.GetCatalogue().Find(Blueprint);
  if (Surface == nullptr || Found == nullptr || Surface->GetTileCount() == 0) {
    return 0;
  }
  FuzzRandom Random(Seed);
  const auto Fits = [&](uint32_t Tile) {
    const auto& Allowed = Found->Biomes;
    return std::find(Allowed.begin(), Allowed.end(),
                     Surface->GetTile(Tile).GetBiome()) != Allowed.end();
  };
  // the middle of a cluster is a tile that fits
  uint32_t Middle = 0;
  for (int Try = 0; Try < 1000 && ClusterDegrees > 0.f; ++Try) {
    Middle = Random.Roll(Surface->GetTileCount());
    if (Fits(Middle)) break;
  }
  // as far from the middle as an angle
  const float Reach =
      ClusterDegrees * static_cast<float>(DetMath::kPi) / 180.f;
  int Queued = 0;
  // a globe may have little of the biome: give up after a fair look
  for (int Try = 0; Queued < Count && Try < Count * 50; ++Try) {
    const uint32_t Tile = Random.Roll(Surface->GetTileCount());
    const BiomeType Biome = Surface->GetTile(Tile).GetBiome();
    if (!Fits(Tile)) continue;
    if (ClusterDegrees > 0.f &&
        DetMath::Acos(std::clamp(
            Surface->GetTileSurfaceNormal(Tile).Dot(
                Surface->GetTileSurfaceNormal(Middle)),
            -1.f, 1.f)) > Reach) {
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

int QueueGroupMove(WorldManager* World, int PlayerId, int Count,
                   uint64_t Seed) {
  ECSHelper& Helper = *World->CompFactory;
  const Globe* Surface = Helper.CurrentGlobe();
  if (Surface == nullptr || Surface->GetTileCount() == 0) return 0;
  const auto Movers =
      World->GetRegistry()
          .view<const MovableComponent, const OwnershipComponent,
                const TransformComponent>();
  std::vector<entt::entity> Mine;
  for (const entt::entity Entity : Movers) {
    if (Movers.get<const OwnershipComponent>(Entity).PlayerID == PlayerId) {
      Mine.push_back(Entity);
    }
  }
  if (Mine.empty()) return 0;
  // a goal the first of them can walk to, which is the one most of an army
  // standing together can
  const entt::entity Lead = Mine.front();
  const BiomeMask Mask = Movers.get<const MovableComponent>(Lead).MovableBiomes;
  const std::vector<uint32_t>& Reach = Helper.PathRegions().Get(*Surface, Mask);
  const uint32_t From =
      Surface->FindTileAt(Movers.get<const TransformComponent>(Lead).Position -
                          Surface->GetCenter());
  FuzzRandom Random(Seed);
  uint32_t Goal = InvalidTileID;
  for (int Try = 0; Try < 1000 && Goal == InvalidTileID; ++Try) {
    const uint32_t Tile = Random.Roll(Surface->GetTileCount());
    if (Tile != From && MaskAllows(Mask, Surface->GetTile(Tile).GetBiome()) &&
        Pathfinder::MayConnect(Reach, From, Tile)) {
      Goal = Tile;
    }
  }
  if (Goal == InvalidTileID) return 0;
  const BiomeType Biome = Surface->GetTile(Goal).GetBiome();
  int Ordered = 0;
  for (const entt::entity Entity : Mine) {
    if (Ordered >= Count) break;
    Helper.CommandQueue->Enqueue(MoveUnitCommand(
        Entity, Surface->GetCenter() + Surface->GetTileSurfacePosition(Goal),
        Surface->GetTileSurfaceNormal(Goal), Biome, PlayerId));
    ++Ordered;
  }
  return Ordered;
}

bool QueueSelectCity(WorldManager* World, int PlayerId, int Index) {
  std::vector<entt::entity> Cities;
  const auto Things = World->GetRegistry().view<const TransformComponent>();
  for (const entt::entity Entity : Things) {
    const auto* Owner =
        World->GetRegistry().try_get<OwnershipComponent>(Entity);
    if (Owner != nullptr && Owner->PlayerID == PlayerId &&
        World->GetRegistry().any_of<CityPopulationComponent>(Entity)) {
      Cities.push_back(Entity);
    }
  }
  std::sort(Cities.begin(), Cities.end());
  if (Index < 0 || Index >= static_cast<int>(Cities.size())) return false;
  const auto& Stands =
      World->GetRegistry().get<TransformComponent>(Cities[Index]);
  // from above, as a click on it would pick it
  World->CompFactory->LocalQueue->Enqueue(SelectAtCursorCommand(
      PlayerId, SimRay(Stands.Position + Stands.Up * 0.1f, -Stands.Up), false));
  return true;
}
