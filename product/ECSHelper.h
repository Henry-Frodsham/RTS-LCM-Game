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
#include "EventBus.h"
#include "EventQueue.h"
#include "RenderQueryFlags.h"
#include "RenderSystem.h"
#include "SimMath.h"
#include "TransformComponent.h"
#include "TraversalComponents.h"
#include "UnitComponents.h"

// creates ECS entities
// seperated from WorldManager to consider future implementation of multiple ECS
// registries this class doesnt wrap entt::registry itself or change its
// behaviour, it simply contains construction templates for common components
class ECSHelper {
 public:
  ECSHelper(entt::registry* Registry, ErrorReporter* Reporter);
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

  EventQueue* FactoryQueue;
  void ChangeEntityVisibility(ChangeEntityVisibilityEvent Event);

  void UpdateAndColludeEntityRanges(EntitiesInRangeUpdateEvent Event);

 private:
  EventBus* FactoryBus;

  ErrorReporter* ParentReporter;

  entt::registry* RegistryToUse = nullptr;

  void CreateAndAddEntity(CreateEntityEvent Event);

  void CreateAndAddOgreComponent(AddOgreComponentEvent Event);

  void CreateAndAddMeshComponent(AddMeshComponentEvent Event);

  void CreateAndAddOwnerShipComponent(AddOwnerShipComponentEvent Event);

  void CreateandAddUnitProductionComponent(AddUnitProductionEvent Event);

  void CreateandAddAttackComponent(AddMeleeAttackEvent Event);

  void CreateandAddHealthComponent(AddHealthEvent Event);

  void CreateAndAddTransformComponent(AddTransformComponentEvent Event);

  void CreateAndAddFacingComponent(AddFacingComponentEvent Event);

  void CreateAndAddFacingArrowComponent(AddFacingArrowComponentEvent Event);

  void CreateAndAddRangeComponent(AddRangeComponentEvent Event);

  void CreateAndAddExistableComponent(AddExistableComponentEvent Event);

  void CreateAndAddMovableComponent(AddMovableComponentEvent Event);

  void IssueRangeRevalEvent(NotifyConsequentialEntityStateChange Notif);

  void OrientateAndAdditionalSetup(OrientateEntityEvent Event);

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
  // identical GlobeInterface round-trip
  std::optional<std::pair<uint32_t, uint32_t>> ResolveMoveTiles(
      const Vec3& StartWorldPos, Ogre::Vector3f DestinationWorldPos);

  void TryUnselectEntity(TryUnselectEntityEvent Event);

  void TryDestroyEntity(TryDestroyEntityEvent Event);

  // write the render side's answers into the owner's components, or hand
  // the object back to be destroyed if the owner died while it was being
  // made. see RenderEvent.h for why the render side never writes them itself
  void ApplySceneNodeCreated(SceneNodeCreatedEvent Event);

  void ApplyOgreEntityCreated(OgreEntityCreatedEvent Event);

  void ApplyFacingArrowCreated(FacingArrowCreatedEvent Event);


  OgreComponent FindEntityFromSceneNodeName(std::string NodeName);

  entt::entity FindEntityFromSceneNode(Ogre::SceneNode* Node);

  entt::entity FindEntityFromOgreEntity(Ogre::Entity* Ent);
};
