// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <entt/entt.hpp>
#include <optional>  // NOLINT(build/include_order)
#include <string>  // NOLINT(build/include_order)
#include <utility>  // NOLINT(build/include_order)

#include "BaseComponents.h"
#include "CityComponents.h"
#include "CommonGameObjectComponents.h"
#include "ECSFactoryEvent.h"
#include "ErrorReporter.h"
#include "EventBus.h"
#include "EventQueue.h"
#include "RenderQueryFlags.h"
#include "SimulationLinks.h"
#include "SimMath.h"
#include "TransformComponent.h"
#include "TraversalComponents.h"
#include "UnitComponents.h"
#include "WorldEvent.h"

// creates ECS entities
// seperated from WorldManager to consider future implementation of multiple ECS
// registries this class doesnt wrap entt::registry itself or change its
// behaviour, it simply contains construction templates for common components
class ECSHelper {
 public:
  ECSHelper(entt::registry* Registry, ErrorReporter* Reporter,
            SimulationLinks WorldLinks);
  ECSHelper() = default;

  // entt::registry::try_get is only defined for a handle the registry still
  // knows about, so anything holding entity handles across frames (a unit
  // selection, say) has to be able to ask before it reaches for a component
  bool IsValidEntity(entt::entity Entity) const {
    return RegistryToUse != nullptr && RegistryToUse->valid(Entity);
  }

  template <typename T>
  T* TryGetComponent(entt::entity entity) {
    return RegistryToUse->try_get<T>(entity);
  }

  // build a whole city or unit at once and return it (see
  // EntityConstructionTemplates.h). the spawn commands on FactoryQueue come
  // here; code already on the world thread, tests included, can call them
  // directly
  entt::entity SpawnCity(const SpawnCityCommand& Command);
  entt::entity SpawnUnit(const SpawnUnitCommand& Command);

  EventQueue* FactoryQueue;

  void UpdateAndColludeEntityRanges(EntitiesInRangeUpdateEvent Event);

 private:
  // the render queue and globe this factory was handed (SimulationLinks.h)
  SimulationLinks Links;

  EventBus* FactoryBus;

  ErrorReporter* ParentReporter;

  entt::registry* RegistryToUse = nullptr;

  void IssueRangeRevalEvent(NotifyConsequentialEntityStateChange Notif);

  void ValidateEntitySelection(TrySelectEntityEvent Event);

  void ValidateEntityMovement(TryMoveEntityEvent Event);

  // turns one owned unit to look at a world point. the counterpart to
  // ValidateEntityMovement for a click that is an order to face rather than
  // an order to walk, and ownership-checked the same way
  void ValidateEntityFacing(TryFaceEntityEvent Event);

  void RequestPathPreview(RequestPathPreviewEvent Event);

  // resolves the tile-graph start/goal for a move (real or preview) given
  // the unit's current position and a destination world position - shared
  // by ValidateEntityMovement and RequestPathPreview since both need the
  // identical lookup. empty when there is no globe yet
  std::optional<std::pair<uint32_t, uint32_t>> ResolveMoveTiles(
      const Vec3& StartWorldPos, const Vec3& DestinationWorldPos);

  void TryUnselectEntity(TryUnselectEntityEvent Event);

  void TryDestroyEntity(TryDestroyEntityEvent Event);
};
