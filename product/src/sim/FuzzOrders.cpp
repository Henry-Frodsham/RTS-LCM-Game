// Copyright (c) 2026 Henry Frodsham
#include "sim/FuzzOrders.h"

#include <algorithm>
#include <string>
#include <vector>

#include "sim/Biome.h"
#include "sim/ECSHelper.h"
#include "sim/Globe.h"
#include "sim/SimCommand.h"
#include "sim/TransformComponent.h"
#include "sim/Treasury.h"

namespace {
constexpr int64_t kFunds = 5000;

struct Place {
  Vec3 Position;
  Vec3 Normal;
  BiomeType Biome;
};

Place RandomPlace(const Globe& World, FuzzRandom* Random) {
  const uint32_t Tile = Random->Roll(World.GetTileCount());
  return {World.GetCenter() + World.GetTileSurfacePosition(Tile),
          World.GetTileSurfaceNormal(Tile), World.GetTile(Tile).GetBiome()};
}

// one of the names, or none if there are none
template <typename Item, typename Name>
std::string Pick(const std::vector<Item>& From, Name Of, FuzzRandom* Random) {
  if (From.empty()) return "";
  return Of(From[Random->Roll(static_cast<uint32_t>(From.size()))]);
}
}  // namespace

void FuzzOrders::Give(WorldManager* World, int PlayerId) {
  ECSHelper& Helper = *World->CompFactory;
  const Globe* Surface = Helper.CurrentGlobe();
  if (Surface == nullptr || Surface->GetTileCount() == 0) return;
  // enough to afford what is tried: the economy is what the sweep is after,
  // not whether a player can pay for it
  if (MoneyOf(World->GetRegistry(), PlayerId) < kFunds) {
    AddMoney(&World->GetRegistry(), PlayerId, kFunds);
  }
  const EntityCatalogue& Catalogue = Helper.GetCatalogue();
  const std::vector<EntityBlueprint>& Blueprints = Catalogue.All();
  const auto Things = World->GetRegistry().view<const TransformComponent>();
  std::vector<entt::entity> Entities(Things.begin(), Things.end());
  const auto Thing = [&]() {
    return Entities.empty()
               ? entt::null
               : Entities[Random.Roll(static_cast<uint32_t>(Entities.size()))];
  };
  // a city's projects and buildings are named by its blueprint: the first
  // city's, as a village's come after it
  const EntityBlueprint* Town = nullptr;
  for (const EntityBlueprint& Each : Blueprints) {
    if (Each.Archetype == EntityArchetype::City && Town == nullptr) {
      Town = &Each;
    }
  }

  const uint32_t Count = 1 + Random.Roll(3);
  for (uint32_t Made = 0; Made < Count; ++Made) {
    const uint32_t Pick100 = Random.Roll(100);
    const Place At = RandomPlace(*Surface, &Random);
    if (Pick100 < 24) {
      // mostly what the wheel offers, where it may stand, and sometimes
      // anything anywhere
      std::vector<WheelOption> Offered = Helper.WheelOptionsFor(PlayerId);
      std::erase_if(Offered, [](const WheelOption& Option) {
        return Option.Kind != WheelActionKind::Spawn;
      });
      std::string Name =
          Pick(Blueprints, [](const EntityBlueprint& B) { return B.Name; },
               &Random);
      Place Where = At;
      if (!Offered.empty() && Random.Roll(5) != 0) {
        const WheelOption& Chosen =
            Offered[Random.Roll(static_cast<uint32_t>(Offered.size()))];
        Name = Chosen.Blueprint;
        for (int Try = 0; Try < 30; ++Try) {
          Where = RandomPlace(*Surface, &Random);
          if (std::find(Chosen.Biomes.begin(), Chosen.Biomes.end(),
                        Where.Biome) != Chosen.Biomes.end()) {
            break;
          }
        }
      }
      Helper.CommandQueue->Enqueue(SpawnBlueprintCommand(
          Name, "fuzz", "fuzz", Where.Position, Where.Normal, Where.Biome,
          PlayerId));
    } else if (Pick100 < 46) {
      // select what stands somewhere, from above, as a click on it would
      const entt::entity Target = Thing();
      if (Target == entt::null) continue;
      const auto& Stands = World->GetRegistry().get<TransformComponent>(Target);
      Helper.LocalQueue->Enqueue(SelectAtCursorCommand(
          PlayerId,
          SimRay(Stands.Position + Stands.Up * 0.1f, -Stands.Up),
          Random.Roll(4) == 0));
    } else if (Pick100 < 49) {
      Helper.LocalQueue->Enqueue(ClearSelectionCommand(PlayerId));
    } else if (Pick100 < 60) {
      Helper.CommandQueue->Enqueue(MoveUnitCommand(
          Thing(), At.Position, At.Normal, At.Biome, PlayerId));
    } else if (Pick100 < 63) {
      Helper.CommandQueue->Enqueue(DestroyEntityCommand(Thing(), PlayerId));
    } else if (Pick100 < 73 && Town != nullptr) {
      // rolled one at a time: compilers differ on which of a call's arguments
      // they work out first, and so would the game a seed plays
      const std::string Project =
          Pick(Town->Projects,
               [](const CityProjectSpec& P) { return P.Name; }, &Random);
      const bool Queued = Random.Roll(2) == 0;
      Helper.CommandQueue->Enqueue(
          StartCityProjectCommand(PlayerId, Project, Queued));
    } else if (Pick100 < 84 && Town != nullptr) {
      const std::string Building =
          Pick(Town->Buildings.Buildings,
               [](const BuildingSpec& B) { return B.Name; }, &Random);
      if (Random.Roll(3) == 0) {
        Helper.CommandQueue->Enqueue(BuySharesCommand(PlayerId, Building));
      } else {
        Helper.CommandQueue->Enqueue(
            FundBuildingCommand(PlayerId, Building, Random.Roll(2) == 0));
      }
    } else if (Pick100 < 94) {
      Helper.CommandQueue->Enqueue(BuildRoadCommand(PlayerId, At.Position));
    } else {
      Helper.CommandQueue->Enqueue(
          PreviewPathCommand(Thing(), At.Position, At.Biome, PlayerId));
    }
  }
}
