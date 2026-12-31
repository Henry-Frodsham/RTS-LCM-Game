// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <entt/entt.hpp>
#include <optional>  // NOLINT(build/include_order)
#include <set>     // NOLINT(build/include_order)
#include <string>  // NOLINT(build/include_order)

#include "sim/BaseComponents.h"
#include "sim/CityComponents.h"
#include "sim/CityHousing.h"
#include "sim/CityBuildings.h"
#include "sim/CityPopulation.h"
#include "sim/CityResources.h"
#include "sim/Caravans.h"
#include "sim/CommonGameObjectComponents.h"
#include "engine/core/EventQueue.h"
#include "sim/TransformComponent.h"
#include "sim/TraversalComponents.h"
#include "sim/UnitBanners.h"
#include "sim/UnitComponents.h"
#include "sim/UnitRenderEvent.h"
#include "sim/WorldEvent.h"

// builds the game's entities, each in one call on the world thread: the
// entity, every component it starts with, and the requests for its render
// objects. ECSHelper::SpawnCity / SpawnUnit call these for the spawn commands.
//
// the render requests go in the order the render side needs them: the scene
// node first, since everything else about the unit is attached to it or
// addressed through it, then the mesh, the owner's tint, the orientation and
// (for a unit) the facing arrow. anything sent about the unit later, a death
// included, queues behind them
namespace EntityTemplates {
// the shape a click picks (SelectableComponent) comes with each command: a
// blueprint gives it as wide and as tall as its mesh, which stands on its
// base at the origin with +Y up, the way TransformComponent::Up is drawn.
// so does what the wheel may offer for it: DestroyableComponent, and what a
// city trains

namespace Detail {
// what every placed game object shares: a mesh, where it stands, who owns it
struct GameObjectSpec {
  const std::string& NodeName;
  const std::string& MeshName;
  const std::string& EntityName;
  const Vec3& InitialPosition;
  const Vec3& SurfaceNormal;
  int PlayerId;
};

inline entt::entity BuildGameObject(entt::registry* Registry,
                                    EventQueue* RenderQueue,
                                    const GameObjectSpec& Spec) {
  const entt::entity Entity = Registry->create();

  Registry->emplace<MeshComponent>(Entity, Spec.MeshName);
  Registry->emplace<TransformComponent>(Entity, Spec.InitialPosition,
                                        Spec.SurfaceNormal);
  Registry->emplace<OwnershipComponent>(Entity, Spec.PlayerId);

  RenderQueue->Enqueue(
      CreateSceneNodeEvent(Entity, Spec.NodeName, Spec.InitialPosition));
  // a city with no mesh is drawn as its zone instead (UpdateCityZoneEvent)
  if (!Spec.MeshName.empty()) {
    RenderQueue->Enqueue(
        CreateUnitMeshEvent(Entity, Spec.EntityName, Spec.MeshName));
  }
  // the mesh reads its owner off a shader parameter, so a player's own
  // selection highlight only shows on their own viewport
  RenderQueue->Enqueue(AddOwnerShipToEntEvent(Entity, Spec.PlayerId));
  RenderQueue->Enqueue(
      RotateEntToSurfaceNormalEvent(Entity, Spec.SurfaceNormal));

  return Entity;
}

// the shape a click picks it by, and the banner that floats over it, if it
// has one
inline void AddPickAndBanner(entt::registry* Registry, entt::entity Entity,
                             float PickRadius, float PickHeight,
                             const std::optional<BannerSpec>& Banner) {
  Registry->emplace<SelectableComponent>(Entity, PickRadius, PickHeight);
  if (Banner) {
    Registry->emplace<BannerComponent>(Entity, *Banner, PickHeight);
  }
}
}  // namespace Detail

// Land: the tiles round it, by biome (LandAround), which its jobs share.
// Coast: its zone touches the sea (FitZone), so it may have a port
inline entt::entity BuildCity(entt::registry* Registry,
                              EventQueue* RenderQueue,
                              const SpawnCityCommand& Command,
                              const BiomeCounts& Land = {},
                              bool Coast = false) {
  const entt::entity Entity = Detail::BuildGameObject(
      Registry, RenderQueue,
      {Command.NodeName, Command.MeshName, Command.EntityName,
       Command.InitialPosition, Command.SurfaceNormal, Command.PlayerId});

  std::optional<BannerSpec> Banner = Command.Banner;
  if (Banner && !Command.Name.empty()) {
    Banner->Caption = Command.Name;
  }
  Detail::AddPickAndBanner(Registry, Entity, Command.PickRadius,
                            Command.PickHeight, Banner);
  Registry->emplace<CityNameComponent>(Entity, Command.Name);
  Registry->emplace<CityPopulationComponent>(
      Entity, StartingPopulation(Command.Population));
  Registry->emplace<CityStockComponent>(
      Entity, StartingStock(Command.Resources, Command.Storage,
                            Command.StartingStock));
  auto& People = Registry->get<CityPopulationComponent>(Entity);
  auto& Buildings = Registry->emplace<CityBuildingsComponent>(
      Entity, StartingBuildings(Command.Buildings, Land, &People.Heads, Coast));
  FoundingStakes(&Buildings, &People, Entity);
  StaggerWork(&Buildings, Entity);
  Registry->emplace<CityProjectsComponent>(Entity).Available =
      Command.Projects;
  if (Command.Road.Enabled()) {
    Registry->emplace<CityRoadsComponent>(Entity).Spec = Command.Road;
  }
  if (Command.Zone.Radius > 0.f) {
    const int32_t Capacity =
        Registry->get<CityPopulationComponent>(Entity).Capacity;
    Registry->emplace<CityZoneComponent>(
        Entity, Command.Zone, Capacity,
        ZoneRadius(Command.Zone, Capacity, Capacity));
  }
  Registry->emplace<ProducesUnitsComponent>(Entity, Command.UnitProdPerM,
                                            Command.Trains);
  Registry->emplace<ExistableComponent>(Entity, Command.AllowedBiomes);
  if (Command.Destroyable) {
    Registry->emplace<DestroyableComponent>(Entity);
  }

  return Entity;
}

inline entt::entity BuildUnit(entt::registry* Registry,
                              EventQueue* RenderQueue,
                              const SpawnUnitCommand& Command) {
  const entt::entity Entity = Detail::BuildGameObject(
      Registry, RenderQueue,
      {Command.NodeName, Command.MeshName, Command.EntityName,
       Command.InitialPosition, Command.SurfaceNormal, Command.PlayerId});

  Detail::AddPickAndBanner(Registry, Entity, Command.PickRadius,
                            Command.PickHeight, Command.Banner);
  if (Command.Destroyable) {
    Registry->emplace<DestroyableComponent>(Entity);
  }
  Registry->emplace<HealthComponent>(Entity, Command.Health, Command.Health);
  // a freshly placed unit has no movement history to take a direction from,
  // so it starts facing an arbitrary tangent of the surface it stands on
  const Vec3 Forward = Command.SurfaceNormal.Perpendicular();
  Registry->emplace<FacingComponent>(Entity, Forward);
  Registry->emplace<FacingArrowComponent>(Entity);
  Registry->emplace<MeleeAttackComponent>(Entity, Command.Power);
  Registry->emplace<RangeCacheComponent>(Entity, Command.Radius);
  Registry->emplace<ExistableComponent>(Entity, Command.AllowedBiomes);
  Registry->emplace<MovableComponent>(Entity, Command.AllowedBiomes,
                                      Command.MoveSpeed);

  RenderQueue->Enqueue(CreateFacingArrowEvent(
      Entity, Command.PlayerId, Forward, Command.SurfaceNormal));

  return Entity;
}

// a trading building's caravan, standing at its home city as Caravan says,
// walking Spec's biomes at its speed, picked as Spec says, with a banner
// captioned Caption. Name names its scene node and mesh
inline entt::entity BuildCaravan(entt::registry* Registry,
                                 EventQueue* RenderQueue,
                                 const CaravanComponent& Caravan,
                                 const CaravanSpec& Spec,
                                 const std::string& Name, const Vec3& Position,
                                 const Vec3& Up, int PlayerId,
                                 const std::string& Caption) {
  const entt::entity Entity = Detail::BuildGameObject(
      Registry, RenderQueue,
      {Name, Spec.Mesh, Name, Position, Up, PlayerId});
  Detail::AddPickAndBanner(Registry, Entity, Spec.PickRadius, Spec.PickHeight,
                            BannerSpec{Spec.Banner, Caption});
  Registry->emplace<MovableComponent>(Entity, Spec.Biomes, Spec.Speed);
  Registry->emplace<CaravanComponent>(Entity, Caravan);
  return Entity;
}
}  // namespace EntityTemplates
