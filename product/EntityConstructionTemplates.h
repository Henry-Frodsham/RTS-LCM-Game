// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <entt/entt.hpp>
#include <set>     // NOLINT(build/include_order)
#include <string>  // NOLINT(build/include_order)

#include "BaseComponents.h"
#include "CityComponents.h"
#include "CommonGameObjectComponents.h"
#include "EventQueue.h"
#include "RenderQueryFlags.h"
#include "TransformComponent.h"
#include "TraversalComponents.h"
#include "UnitComponents.h"
#include "UnitRenderEvent.h"
#include "WorldEvent.h"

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
// the shapes a click picks (SelectableComponent), as wide and as tall as the
// bounds of resources/globe/mesh/unit.mesh (0.025 x 0.1 x 0.025) and
// city.mesh (0.045 x 0.027 x 0.045). both meshes stand on their base at the
// origin with +Y up, the way TransformComponent::Up is drawn. boats use
// unit.mesh too
inline constexpr float kUnitPickRadius = 0.0125f;
inline constexpr float kUnitPickHeight = 0.1f;
inline constexpr float kCityPickRadius = 0.0225f;
inline constexpr float kCityPickHeight = 0.027f;

namespace Detail {
// what every placed game object shares: a mesh, where it stands, who owns it
struct GameObjectSpec {
  const std::string& NodeName;
  const std::string& MeshName;
  const std::string& EntityName;
  const Vec3& InitialPosition;
  const Vec3& SurfaceNormal;
  Player* GamePlayer;
  int PlayerId;
};

inline entt::entity BuildGameObject(entt::registry* Registry,
                                    EventQueue* RenderQueue,
                                    const GameObjectSpec& Spec) {
  const entt::entity Entity = Registry->create();

  Registry->emplace<MeshComponent>(Entity, Spec.MeshName);
  Registry->emplace<TransformComponent>(Entity, Spec.InitialPosition,
                                        Spec.SurfaceNormal);
  Registry->emplace<OwnershipComponent>(Entity, Spec.PlayerId,
                                        Spec.GamePlayer);

  RenderQueue->Enqueue(
      CreateSceneNodeEvent(Entity, Spec.NodeName, Spec.InitialPosition));
  RenderQueue->Enqueue(CreateOgreEntityEvent(Entity, Spec.EntityName,
                                             Spec.MeshName,
                                             RenderQueryFlags::kSelectableUnit));
  // the mesh reads its owner off a shader parameter, so a player's own
  // selection highlight only shows on their own viewport
  RenderQueue->Enqueue(AddOwnerShipToEntEvent(Entity, Spec.PlayerId));
  RenderQueue->Enqueue(
      RotateEntToSurfaceNormalEvent(Entity, Spec.SurfaceNormal));

  return Entity;
}
}  // namespace Detail

inline entt::entity BuildCity(entt::registry* Registry,
                              EventQueue* RenderQueue,
                              const SpawnCityCommand& Command) {
  const entt::entity Entity = Detail::BuildGameObject(
      Registry, RenderQueue,
      {Command.NodeName, Command.MeshName, Command.EntityName,
       Command.InitialPosition, Command.SurfaceNormal, Command.GamePlayer,
       Command.PlayerId});

  Registry->emplace<SelectableComponent>(Entity, kCityPickRadius,
                                         kCityPickHeight);
  Registry->emplace<ProducesUnitsComponent>(Entity, Command.UnitProdPerM);
  Registry->emplace<ExistableComponent>(Entity, Command.AllowedBiomes);

  return Entity;
}

inline entt::entity BuildUnit(entt::registry* Registry,
                              EventQueue* RenderQueue,
                              const SpawnUnitCommand& Command) {
  const entt::entity Entity = Detail::BuildGameObject(
      Registry, RenderQueue,
      {Command.NodeName, Command.MeshName, Command.EntityName,
       Command.InitialPosition, Command.SurfaceNormal, Command.GamePlayer,
       Command.PlayerId});

  Registry->emplace<SelectableComponent>(Entity, kUnitPickRadius,
                                         kUnitPickHeight);
  Registry->emplace<HealthComponent>(Entity, Command.Health, Command.Health);
  // a freshly placed unit has no movement history to take a direction from,
  // so it starts facing an arbitrary tangent of the surface it stands on
  const Vec3 Forward = Command.SurfaceNormal.Perpendicular();
  Registry->emplace<FacingComponent>(Entity, Forward);
  Registry->emplace<FacingArrowComponent>(Entity);
  Registry->emplace<MeleeAttackComponent>(Entity, Command.Power);
  Registry->emplace<RangeCacheComponent>(Entity, std::set<entt::entity>(),
                                         Command.Radius);
  Registry->emplace<ExistableComponent>(Entity, Command.AllowedBiomes);
  Registry->emplace<MovableComponent>(Entity, Command.AllowedBiomes,
                                      Command.MoveSpeed);

  RenderQueue->Enqueue(CreateFacingArrowEvent(
      Entity, Command.PlayerId, Forward, Command.SurfaceNormal));

  return Entity;
}
}  // namespace EntityTemplates
