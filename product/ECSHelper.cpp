// Copyright (c) 2025 Henry Frodsham
#include "ECSHelper.h"

#include <string>

#include "OgreConversions.h"
#include "RenderEvent.h"

// helper class responsible for creating components
// however, doesnt manage or evaluate components
// (thats worldmanagers job)
ECSHelper::ECSHelper(entt::registry* Registry, ErrorReporter* Reporter)
    : RegistryToUse(Registry), ParentReporter(Reporter) {
  FactoryBus = new EventBus();
  FactoryQueue = new EventQueue(FactoryBus);

  FactoryBus->Subscribe<CreateEntityEvent>(
      std::bind(&ECSHelper::CreateAndAddEntity, this, std::placeholders::_1));
  FactoryBus->Subscribe<RequestSceneNodeEvent>(
      std::bind(&ECSHelper::RequestSceneNode, this, std::placeholders::_1));
  FactoryBus->Subscribe<AddMeshComponentEvent>(std::bind(
      &ECSHelper::CreateAndAddMeshComponent, this, std::placeholders::_1));
  FactoryBus->Subscribe<AddOwnerShipComponentEvent>(std::bind(
      &ECSHelper::CreateAndAddOwnerShipComponent, this, std::placeholders::_1));
  FactoryBus->Subscribe<AddTransformComponentEvent>(std::bind(
      &ECSHelper::CreateAndAddTransformComponent, this, std::placeholders::_1));
  FactoryBus->Subscribe<OrientateEntityEvent>(std::bind(
      &ECSHelper::OrientateAndAdditionalSetup, this, std::placeholders::_1));
  FactoryBus->Subscribe<AddUnitProductionEvent>(
      std::bind(&ECSHelper::CreateandAddUnitProductionComponent, this,
                std::placeholders::_1));
  FactoryBus->Subscribe<AddHealthEvent>(std::bind(
      &ECSHelper::CreateandAddHealthComponent, this, std::placeholders::_1));
  FactoryBus->Subscribe<AddFacingComponentEvent>(std::bind(
      &ECSHelper::CreateAndAddFacingComponent, this, std::placeholders::_1));
  FactoryBus->Subscribe<AddFacingArrowComponentEvent>(
      std::bind(&ECSHelper::CreateAndAddFacingArrowComponent, this,
                std::placeholders::_1));
  FactoryBus->Subscribe<AddMeleeAttackEvent>(std::bind(
      &ECSHelper::CreateandAddAttackComponent, this, std::placeholders::_1));
  FactoryBus->Subscribe<AddRangeComponentEvent>(std::bind(
      &ECSHelper::CreateAndAddRangeComponent, this, std::placeholders::_1));
  FactoryBus->Subscribe<AddExistableComponentEvent>(std::bind(
      &ECSHelper::CreateAndAddExistableComponent, this, std::placeholders::_1));
  FactoryBus->Subscribe<AddMovableComponentEvent>(std::bind(
      &ECSHelper::CreateAndAddMovableComponent, this, std::placeholders::_1));
  FactoryBus->Subscribe<NotifyConsequentialEntityStateChange>(
      std::bind(&ECSHelper::IssueRangeRevalEvent, this, std::placeholders::_1));
  FactoryBus->Subscribe<EntitiesInRangeUpdateEvent>(std::bind(
      &ECSHelper::UpdateAndColludeEntityRanges, this, std::placeholders::_1));
  FactoryBus->Subscribe<TrySelectEntityEvent>(std::bind(
      &ECSHelper::ValidateEntitySelection, this, std::placeholders::_1));
  FactoryBus->Subscribe<TryMoveEntityEvent>(std::bind(
      &ECSHelper::ValidateEntityMovement, this, std::placeholders::_1));
  FactoryBus->Subscribe<TryFaceEntityEvent>(std::bind(
      &ECSHelper::ValidateEntityFacing, this, std::placeholders::_1));
  FactoryBus->Subscribe<RequestPathPreviewEvent>(
      std::bind(&ECSHelper::RequestPathPreview, this, std::placeholders::_1));
  FactoryBus->Subscribe<TryUnselectEntityEvent>(
      std::bind(&ECSHelper::TryUnselectEntity, this, std::placeholders::_1));
  FactoryBus->Subscribe<TryDestroyEntityEvent>(
      std::bind(&ECSHelper::TryDestroyEntity, this, std::placeholders::_1));
}

void ECSHelper::CreateAndAddEntity(CreateEntityEvent Event) {
  *Event.CreatedEntity = RegistryToUse->create();
}

// the creation requests below never wait for an answer. the render side
// keeps what it makes under the unit's entity, and handles its queue in
// order, so anything sent about the unit afterwards - a mesh to attach, an
// owner to tint by, a death - finds what was asked for before it
void ECSHelper::RequestSceneNode(RequestSceneNodeEvent Event) {
  RenderSystem::GetInstance().RenderQueue->Enqueue(CreateSceneNodeEvent(
      *Event.Entity, Event.NodeName, Event.InitialPosition));
}

void ECSHelper::CreateAndAddMeshComponent(AddMeshComponentEvent Event) {
  RegistryToUse->emplace<MeshComponent>(*Event.Entity, Event.MeshName);

  RenderSystem::GetInstance().RenderQueue->Enqueue(CreateOgreEntityEvent(
      *Event.Entity, Event.EntityName, Event.MeshName,
      RenderQueryFlags::kSelectableUnit));
}

void ECSHelper::CreateandAddUnitProductionComponent(
    AddUnitProductionEvent Event) {
  auto& Component = RegistryToUse->emplace<ProducesUnitsComponent>(
      *Event.Entity, Event.ProdPerM);
}
void ECSHelper::CreateandAddHealthComponent(AddHealthEvent Event) {
  auto& Component = RegistryToUse->emplace<HealthComponent>(
      *Event.Entity, Event.Health, Event.Health);
}
void ECSHelper::CreateAndAddTransformComponent(
    AddTransformComponentEvent Event) {
  RegistryToUse->emplace<TransformComponent>(*Event.Entity,
                                             ToSim(Event.Position),
                                             ToSim(Event.SurfaceNormal));
}
void ECSHelper::CreateAndAddFacingComponent(AddFacingComponentEvent Event) {
  RegistryToUse->emplace<FacingComponent>(
      *Event.Entity, ToSim(Event.SurfaceNormal).Perpendicular());
}
void ECSHelper::CreateAndAddFacingArrowComponent(
    AddFacingArrowComponentEvent Event) {
  const OwnershipComponent* Ownership =
      RegistryToUse->try_get<OwnershipComponent>(*Event.Entity);
  const FacingComponent* Facing =
      RegistryToUse->try_get<FacingComponent>(*Event.Entity);
  const TransformComponent* Transform =
      RegistryToUse->try_get<TransformComponent>(*Event.Entity);
  if (!Ownership || !Facing || !Transform) {
    ParentReporter->EnqueueError(ErrorDetail::CreateError(
        ErrorCode::ECS_WRONG_CREATION_ORDER,
        "a facing arrow needs the unit's ownership, facing and transform "
        "first"));
    return;
  }

  RegistryToUse->emplace<FacingArrowComponent>(*Event.Entity);

  RenderSystem::GetInstance().RenderQueue->Enqueue(CreateFacingArrowEvent(
      *Event.Entity, Ownership->PlayerID, ToOgre(Facing->Forward),
      ToOgre(Transform->Up)));
}
void ECSHelper::CreateandAddAttackComponent(AddMeleeAttackEvent Event) {
  auto& Component =
      RegistryToUse->emplace<MeleeAttackComponent>(*Event.Entity, Event.Damage);
}


void ECSHelper::CreateAndAddOwnerShipComponent(
    AddOwnerShipComponentEvent Event) {
  RegistryToUse->emplace_or_replace<OwnershipComponent>(
      *Event.Entity, Event.PlayerID, Event.GamePlayer);

  // the mesh reads its owner off a shader parameter, so a player's own
  // selection highlight only shows on their own viewport
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      AddOwnerShipToEntEvent(*Event.Entity, Event.PlayerID));
}

void ECSHelper::CreateAndAddRangeComponent(AddRangeComponentEvent Event) {
  std::set<entt::entity> EmptyRangeContainer;
  auto& Component = RegistryToUse->emplace<RangeCacheComponent>(
      *Event.Entity, EmptyRangeContainer, Event.Range);
}

void ECSHelper::CreateAndAddExistableComponent(
    AddExistableComponentEvent Event) {
  auto& Component = RegistryToUse->emplace<ExistableComponent>(
      *Event.Entity, Event.ExistableBiomes);
}

void ECSHelper::CreateAndAddMovableComponent(AddMovableComponentEvent Event) {
  auto& Component = RegistryToUse->emplace<MovableComponent>(
      *Event.Entity, Event.MovableBiomes, Event.MoveSpeed);
}

void ECSHelper::OrientateAndAdditionalSetup(OrientateEntityEvent Event) {
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      RotateEntToSurfaceNormalEvent(*Event.Entity, Event.SurfaceNormal));
  // a new unit's range cache starts empty, and so do those of the units
  // already around it as far as it is concerned
  FactoryQueue->Enqueue(NotifyConsequentialEntityStateChange(*Event.Entity));
}

void ECSHelper::ValidateEntitySelection(TrySelectEntityEvent Event) {
  if (!RegistryToUse->valid(Event.Entity) || !Event.TryingPlayer) {
    return;
  }
  OwnershipComponent* OComp =
      RegistryToUse->try_get<OwnershipComponent>(Event.Entity);
  MeshComponent* MeshComp = RegistryToUse->try_get<MeshComponent>(Event.Entity);
  if (!OComp || !MeshComp) {
    return;
  }

  if (OComp->GamePlayer == Event.TryingPlayer) {
    // success
    RenderSystem& Rs = RenderSystem::GetInstance();
    Rs.RenderQueue->Enqueue(ChangeEntMaterialEvent(Event.Entity, "RED_UNIT"));

    // the indicators are deliberately not touched here. being selected is one
    // of two reasons a unit shows a health bar and an arrow, and the other
    // (having recently been damaged) is not visible from this function - so
    // the answer is left to the one pass that can see both, and all this does
    // is record who did the selecting
    RegistryToUse->emplace_or_replace<SelectedComponent>(Event.Entity,
                                                        OComp->PlayerID);
    Event.Respond();
  }
}

// a click on the map is an order to face that way. nothing about the unit's
// position or its path changes - only which way it is pointing, which is what
// decides whether IsTargetWithinFrontArc will let its attacks land
void ECSHelper::ValidateEntityFacing(TryFaceEntityEvent Event) {
  if (!RegistryToUse->valid(Event.Entity) || !Event.TryingPlayer) {
    return;
  }

  OwnershipComponent* OComp =
      RegistryToUse->try_get<OwnershipComponent>(Event.Entity);
  TransformComponent* Transform =
      RegistryToUse->try_get<TransformComponent>(Event.Entity);
  FacingComponent* Facing =
      RegistryToUse->try_get<FacingComponent>(Event.Entity);
  if (!OComp || !Transform || !Facing) {
    return;
  }

  if (OComp->GamePlayer != Event.TryingPlayer) {
    return;
  }

  if (!ComputeSurfaceFacing(Transform->Position, ToSim(Event.TargetPoint),
                            Transform->Up, &Facing->Forward)) {
    return;
  }

  FacingArrowComponent* Arrow =
      RegistryToUse->try_get<FacingArrowComponent>(Event.Entity);
  if (Arrow) {
    RenderSystem::GetInstance().RenderQueue->Enqueue(
        UpdateFacingArrowOrientationEvent(
            Event.Entity, ToOgre(Facing->Forward), ToOgre(Transform->Up)));
  }
}

void ECSHelper::ValidateEntityMovement(TryMoveEntityEvent Event) {
  if (!RegistryToUse->valid(Event.Entity) || !Event.TryingPlayer) {
    return;
  }
  OwnershipComponent* OComp =
      RegistryToUse->try_get<OwnershipComponent>(Event.Entity);
  TransformComponent* Transform =
      RegistryToUse->try_get<TransformComponent>(Event.Entity);
  MovableComponent* MovComp =
      RegistryToUse->try_get<MovableComponent>(Event.Entity);
  if (!OComp || !Transform || !MovComp) {
    return;
  }
  if (!MovComp->MovableBiomes.at(Event.SelectedBiome)) {
    return;
  }
  if (OComp->GamePlayer == Event.TryingPlayer) {
    // success - resolve the tile-graph endpoints and hand off to the
    // incremental pathfinder rather than teleporting directly. The actual
    // walk happens in WorldManager::AdvanceMovingEntities once a path is
    // found (WorldManager::AdvancePathRequests)
    const auto Tiles = ResolveMoveTiles(Transform->Position, Event.Position);
    if (!Tiles) {
      ParentReporter->EnqueueError(
          ErrorDetail::CreateError(ErrorCode::PATH_INVALID_TILE));
      return;
    }
    const auto [StartTile, GoalTile] = *Tiles;

    // a new move order stops the unit where it is and re-routes, rather
    // than letting it glide on the old path while the new search resolves.
    // also drops any in-flight preview so it can't linger once the unit is
    // actually walking a different path
    MovComp->Path.clear();
    MovComp->PreviewPath.clear();
    RegistryToUse->remove<PathPreviewRequestComponent>(Event.Entity);
    RenderSystem::GetInstance().RenderQueue->Enqueue(
        UpdatePathPreviewEvent({}, false));

    RegistryToUse->emplace_or_replace<PathRequestComponent>(
        Event.Entity, GoalTile,
        Pathfinder::BeginSearch(
            *RenderSystem::GetInstance().GetGlobeInterface()->GetGlobe(),
            StartTile, GoalTile));
  }
}

void ECSHelper::RequestPathPreview(RequestPathPreviewEvent Event) {
  if (!RegistryToUse->valid(Event.Entity) || !Event.TryingPlayer) {
    return;
  }
  OwnershipComponent* OComp =
      RegistryToUse->try_get<OwnershipComponent>(Event.Entity);
  TransformComponent* Transform =
      RegistryToUse->try_get<TransformComponent>(Event.Entity);
  MovableComponent* MovComp =
      RegistryToUse->try_get<MovableComponent>(Event.Entity);
  if (!OComp || !Transform || !MovComp) {
    return;
  }
  if (!MovComp->MovableBiomes.at(Event.SelectedBiome)) {
    return;
  }
  if (OComp->GamePlayer != Event.TryingPlayer) {
    return;
  }

  // unlike a real move order, a preview missing its tiles is a constant,
  // expected occurrence while dragging over water/mountains - not an error
  const auto Tiles = ResolveMoveTiles(Transform->Position, Event.Position);
  if (!Tiles) {
    return;
  }
  const auto [StartTile, GoalTile] = *Tiles;

  RegistryToUse->emplace_or_replace<PathPreviewRequestComponent>(
      Event.Entity, GoalTile,
      Pathfinder::BeginSearch(
          *RenderSystem::GetInstance().GetGlobeInterface()->GetGlobe(),
          StartTile, GoalTile));
}

std::optional<std::pair<uint32_t, uint32_t>> ECSHelper::ResolveMoveTiles(
    const Vec3& StartWorldPos, Ogre::Vector3f DestinationWorldPos) {
  GlobeInterface* GInt = RenderSystem::GetInstance().GetGlobeInterface();
  const uint32_t GoalTile = GInt->FindTileAtWorldPosition(DestinationWorldPos);
  const uint32_t StartTile =
      GInt->FindTileAtWorldPosition(ToOgre(StartWorldPos));

  if (GoalTile == InvalidTileID || StartTile == InvalidTileID) {
    return std::nullopt;
  }
  return std::make_pair(StartTile, GoalTile);
}

void ECSHelper::TryUnselectEntity(TryUnselectEntityEvent Event) {
  if (!RegistryToUse->valid(Event.Entity)) {
    return;
  }
  MeshComponent* MeshComp = RegistryToUse->try_get<MeshComponent>(Event.Entity);
  if (!MeshComp) {
    return;
  }
  RenderSystem& Rs = RenderSystem::GetInstance();
  Rs.RenderQueue->Enqueue(ChangeEntMaterialEvent(Event.Entity, "WHITE"));

  // dropping the component is all that happens here - see
  // ValidateEntitySelection. a unit deselected mid fight keeps its indicators
  // until the damage window runs out, which is the behaviour you want and not
  // something this function is in a position to decide
  RegistryToUse->remove<SelectedComponent>(Event.Entity);
}

void ECSHelper::TryDestroyEntity(TryDestroyEntityEvent Event) {
  if (!RegistryToUse->valid(Event.Entity)) {
    return;
  }
  // the same as a death in combat (see WorldManager::EvaluateTickerComponents):
  // the unit's render objects go, and so does the entity. destroying only the
  // render side used to leave the entity behind with
  // OgreComponent/MeshComponent pointing at freed Ogre objects, which combat
  // then read the next tick.
  //
  // objects the render side hasn't made yet are made and then destroyed in
  // turn - see DestroyUnitRenderObjectsEvent
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      DestroyUnitRenderObjectsEvent(Event.Entity));

  // anything still holding this handle (range caches, InCombatComponent's
  // Attacker, the selection) checks registry.valid() before using it
  RegistryToUse->destroy(Event.Entity);
}

void ECSHelper::UpdateAndColludeEntityRanges(EntitiesInRangeUpdateEvent Event) {
  // the answer can arrive after the unit it was about has died
  if (!RegistryToUse->valid(Event.Unit)) {
    return;
  }

  auto RangeView = RegistryToUse->view<HealthComponent, OwnershipComponent,
                                       RangeCacheComponent>();

  std::vector<entt::entity> RelevantEntities;
  RangeCacheComponent* RangeCompToUpdate =
      RegistryToUse->try_get<RangeCacheComponent>(Event.Unit);
  OwnershipComponent* EntityOfInterestOwnership =
      RegistryToUse->try_get<OwnershipComponent>(Event.Unit);

  if (!RangeCompToUpdate || !EntityOfInterestOwnership) {
    return;
  }
  for (auto Entity : RangeView) {
    auto& Ownership = RangeView.get<OwnershipComponent>(Entity);

    if (!Event.EntitiesInRange.contains(Entity)) {
      continue;
    }

    if (Ownership.PlayerID != EntityOfInterestOwnership->PlayerID) {
      RelevantEntities.push_back(Entity);
    }
  }
  RangeCompToUpdate->EntitiesInRange =
      std::set<entt::entity>(RelevantEntities.begin(), RelevantEntities.end());
}

void ECSHelper::IssueRangeRevalEvent(
    NotifyConsequentialEntityStateChange Notif) {
  RenderSystem& Rs = RenderSystem::GetInstance();
  if (!RegistryToUse->valid(Notif.Entity)) {
    return;
  }

  RangeCacheComponent* RangeComp =
      RegistryToUse->try_get<RangeCacheComponent>(Notif.Entity);

  // also force entities currently in this entities cache to re evaluate
  // dont simply add/remove based on whether this entity can see it (since they
  // may have varying ranges)
  if (RangeComp) {
    for (auto Entity : RangeComp->EntitiesInRange) {
      if (!RegistryToUse->valid(Entity)) {
        continue;
      }
      RangeCacheComponent* EntInRangeComp =
          RegistryToUse->try_get<RangeCacheComponent>(Entity);

      // if this is invalid, then let WorldManager throw them out
      if (!EntInRangeComp) {
        continue;
      }
      Rs.RenderQueue->Enqueue(
          RevalEntityRangeEvent(Entity, FactoryQueue, EntInRangeComp->Range));
    }
    Rs.RenderQueue->Enqueue(
        RevalEntityRangeEvent(Notif.Entity, FactoryQueue, RangeComp->Range));
  }
}
