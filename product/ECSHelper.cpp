// Copyright (c) 2025 Henry Frodsham
#include "ECSHelper.h"

#include <string>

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
  FactoryBus->Subscribe<AddOgreComponentEvent>(std::bind(
      &ECSHelper::CreateAndAddOgreComponent, this, std::placeholders::_1));
  FactoryBus->Subscribe<AddMeshComponentEvent>(std::bind(
      &ECSHelper::CreateAndAddMeshComponent, this, std::placeholders::_1));
  FactoryBus->Subscribe<AddOwnerShipComponentEvent>(std::bind(
      &ECSHelper::CreateAndAddOwnerShipComponent, this, std::placeholders::_1));
  FactoryBus->Subscribe<MoveEntityAlongSphericalEvent>(std::bind(
      &ECSHelper::MoveEntityAlongSpherical, this, std::placeholders::_1));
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

  // the render side's answers to the creation requests above. they arrive on
  // this queue so the only thread that ever writes a render pointer into a
  // component is the one that owns the registry
  FactoryBus->Subscribe<SceneNodeCreatedEvent>(std::bind(
      &ECSHelper::ApplySceneNodeCreated, this, std::placeholders::_1));
  FactoryBus->Subscribe<OgreEntityCreatedEvent>(std::bind(
      &ECSHelper::ApplyOgreEntityCreated, this, std::placeholders::_1));
  FactoryBus->Subscribe<FacingArrowCreatedEvent>(std::bind(
      &ECSHelper::ApplyFacingArrowCreated, this, std::placeholders::_1));
}

void ECSHelper::CreateAndAddEntity(CreateEntityEvent Event) {
  *Event.CreatedEntity = RegistryToUse->create();
}

void ECSHelper::CreateAndAddOgreComponent(AddOgreComponentEvent Event) {
  RenderSystem& Rs = RenderSystem::GetInstance();

  RegistryToUse->emplace<OgreComponent>(*Event.Entity, nullptr,
                                        Event.NodeName);

  // EntityNode stays null until ApplySceneNodeCreated hears back
  Rs.RenderQueue->Enqueue(CreateSceneNodeEvent(
      *Event.Entity, Event.NodeName, Event.InitialPosition, FactoryQueue));
}

void ECSHelper::CreateAndAddMeshComponent(AddMeshComponentEvent Event) {
  RenderSystem& Rs = RenderSystem::GetInstance();

  OgreComponent* EntOgreComp =
      RegistryToUse->try_get<OgreComponent>(*Event.Entity);
  if (!EntOgreComp) {
    ParentReporter->EnqueueError(ErrorDetail::CreateError(
        ErrorCode::ECS_WRONG_CREATION_ORDER,
        "failed to create MeshComponent due to this entity not having a "
        "OgreComponent to attach to"));
    return;
  }

  RegistryToUse->emplace<MeshComponent>(*Event.Entity, nullptr,
                                        Event.MeshName, Event.EntityName);

  // attached on the render side by node name, so this doesn't have to wait
  // for the node's own reply. Entity stays null until ApplyOgreEntityCreated
  Rs.RenderQueue->Enqueue(CreateOgreEntityEvent(
      *Event.Entity, Event.EntityName, Event.MeshName, EntOgreComp->NodeName,
      RenderQueryFlags::kSelectableUnit, FactoryQueue));
}

// the three Apply functions below are where a render object meets the
// registry. each one checks the owner first: registry.valid() also compares
// the entity's version, so an owner that died and had its id handed to a new
// entity in the meantime is still recognised as gone.
//
// an orphaned scene node is handed straight back to be destroyed - the unit's
// death could not destroy a node it had not heard about yet. that takes
// whatever is attached to it and every child node with it, which is why the
// mesh entity and the facing arrow are never destroyed separately here: both
// hang off the unit's node, and destroying them as well would free them twice
void ECSHelper::ApplySceneNodeCreated(SceneNodeCreatedEvent Event) {
  OgreComponent* Component =
      RegistryToUse->valid(Event.Owner)
          ? RegistryToUse->try_get<OgreComponent>(Event.Owner)
          : nullptr;

  if (Component && Component->EntityNode == nullptr) {
    Component->EntityNode = Event.Node;
    return;
  }

  // the owner is gone. a node that was handed back by name because one with
  // that name already existed (see RenderSystem::CreateSceneNodeFromEvent)
  // belongs to whoever made it first, so only a node nobody else holds is
  // destroyed
  if (!Component && FindEntityFromSceneNode(Event.Node) == entt::null) {
    RenderSystem::GetInstance().RenderQueue->Enqueue(
        DestroyNodeEvent(Event.Node));
  }
}

void ECSHelper::ApplyOgreEntityCreated(OgreEntityCreatedEvent Event) {
  if (!RegistryToUse->valid(Event.Owner)) {
    return;  // went with its scene node, see above
  }
  MeshComponent* Component =
      RegistryToUse->try_get<MeshComponent>(Event.Owner);
  if (Component && Component->Entity == nullptr) {
    Component->Entity = Event.Entity;
  }
}

void ECSHelper::ApplyFacingArrowCreated(FacingArrowCreatedEvent Event) {
  if (!RegistryToUse->valid(Event.Owner)) {
    return;  // a child of the unit's scene node, so went with it
  }
  FacingArrowComponent* Component =
      RegistryToUse->try_get<FacingArrowComponent>(Event.Owner);
  if (Component && Component->ArrowNode == nullptr) {
    Component->ArrowNode = Event.Node;
    Component->ArrowObject = Event.Object;
  }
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
void ECSHelper::CreateAndAddFacingComponent(AddFacingComponentEvent Event) {
  RegistryToUse->emplace<FacingComponent>(
      *Event.Entity, Event.SurfaceNormal.perpendicular().normalisedCopy());
}
void ECSHelper::CreateAndAddFacingArrowComponent(
    AddFacingArrowComponentEvent Event) {
  RenderSystem& Rs = RenderSystem::GetInstance();
  // the retry below would otherwise go round forever for a unit that died
  // before its scene node came back
  if (!RegistryToUse->valid(*Event.Entity)) {
    return;
  }
  try {
    OgreComponent& EntOgreComp =
        RegistryToUse->get<OgreComponent>(*Event.Entity);
    MeshComponent& EntMeshComp =
        RegistryToUse->get<MeshComponent>(*Event.Entity);

    // same ordering issue as CreateAndAddOwnerShipComponent - retry until
    // both the scene node and mesh entity this arrow parents/anchors to
    // exist
    if (EntOgreComp.EntityNode != nullptr && EntMeshComp.Entity != nullptr) {
      OwnershipComponent& EntOwnership =
          RegistryToUse->get<OwnershipComponent>(*Event.Entity);
      FacingComponent& Facing =
          RegistryToUse->get<FacingComponent>(*Event.Entity);

      auto& Component = RegistryToUse->emplace<FacingArrowComponent>(
          *Event.Entity, nullptr, nullptr);

      const Ogre::Vector3f WorldUp =
          EntOgreComp.EntityNode->getOrientation() * Ogre::Vector3::UNIT_Y;

      // ArrowNode/ArrowObject stay null until ApplyFacingArrowCreated
      Rs.RenderQueue->Enqueue(CreateFacingArrowEvent(
          *Event.Entity, FactoryQueue, EntOgreComp.EntityNode, EntMeshComp.Entity, EntOwnership.PlayerID,
          Facing.Forward, WorldUp));
    } else {
      FactoryQueue->Enqueue(Event);
    }
  } catch (std::exception e) {
  }
}
void ECSHelper::CreateandAddAttackComponent(AddMeleeAttackEvent Event) {
  auto& Component =
      RegistryToUse->emplace<MeleeAttackComponent>(*Event.Entity, Event.Damage);
}
void ECSHelper::ChangeEntityVisibility(ChangeEntityVisibilityEvent Event) {
  RenderSystem& Rs = RenderSystem::GetInstance();

  try {
    OgreComponent Comp = FindEntityFromSceneNodeName(Event.NodeName);
    if (Comp.EntityNode != nullptr) {
      Comp.EntityNode->setVisible(Event.Visible);
    }
  } catch (std::exception& e) {
    ParentReporter->EnqueueError(ErrorDetail::CreateError(
        ErrorCode::ECS_WRONG_CREATION_ORDER,
        "failed to create MeshComponent due to this entity not having a "
        "OgreComponent to attach to"));
    return;
  }
}

void ECSHelper::MoveEntityAlongSpherical(MoveEntityAlongSphericalEvent Event) {
  RenderSystem& Rs = RenderSystem::GetInstance();
  Ogre::Vector3 Pos = Event.Unit->getParentSceneNode()->getPosition();

  Ogre::Vector3 globeCenter = Ogre::Vector3(0.5f, 0.f, -5.f);
  float radius = (Pos - globeCenter).length();

  Ogre::Vector3 newDir = (Event.TargetPos - globeCenter).normalisedCopy();
  Ogre::Vector3 newPos = globeCenter + newDir * radius;

  Rs.RenderQueue->Enqueue(SetEntPositionEvent(Event.Unit, newPos));
}

void ECSHelper::CreateAndAddOwnerShipComponent(
    AddOwnerShipComponentEvent Event) {
  RenderSystem& Rs = RenderSystem::GetInstance();
  if (!RegistryToUse->valid(*Event.Entity)) {
    return;  // died before its scene node came back - stop retrying
  }
  try {
    OgreComponent& EntOgreComp =
        RegistryToUse->get<OgreComponent>(*Event.Entity);

    if (RegistryToUse->try_get<OwnershipComponent>(*Event.Entity) == nullptr) {
      auto& Component = RegistryToUse->emplace<OwnershipComponent>(
          *Event.Entity, Event.PlayerID, Event.GamePlayer);
    }

    // ordering is very tricky for this, because when this runs the first time
    // the scenenode and entity havent been created good news is we can just
    // callback this and run it again until it works
    if (EntOgreComp.EntityNode != nullptr) {
      Rs.RenderQueue->Enqueue(
          AddOwnerShipToEntEvent(EntOgreComp.EntityNode, Event.PlayerID));
    } else {
      FactoryQueue->Enqueue(Event);
    }
  } catch (std::exception e) {
  }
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
  RenderSystem& Rs = RenderSystem::GetInstance();
  if (!RegistryToUse->valid(*Event.Entity)) {
    return;  // died before its mesh came back - stop retrying
  }
  try {
    MeshComponent* EntOgreComp =
        RegistryToUse->try_get<MeshComponent>(*Event.Entity);
    if (!EntOgreComp) {
      return;
    }

    if (EntOgreComp->Entity != nullptr) {
      Rs.RenderQueue->Enqueue(RotateEntToSurfaceNormalEvent(
          EntOgreComp->Entity, Event.SurfaceNormal));
      FactoryQueue->Enqueue(
          NotifyConsequentialEntityStateChange(EntOgreComp->Entity));
    } else {
      FactoryQueue->Enqueue(Event);
    }
  } catch (std::exception e) {
  }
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
    Rs.RenderQueue->Enqueue(
        ChangeEntMaterialEvent(MeshComp->Entity, "RED_UNIT"));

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
  OgreComponent* OgreComp =
      RegistryToUse->try_get<OgreComponent>(Event.Entity);
  FacingComponent* Facing =
      RegistryToUse->try_get<FacingComponent>(Event.Entity);
  if (!OComp || !OgreComp || !Facing || !OgreComp->EntityNode) {
    return;
  }

  if (OComp->GamePlayer != Event.TryingPlayer) {
    return;
  }

  // local +Y is the surface normal once RotateEntityToSurfaceNormal has run,
  // the same way AdvanceMovingEntities reads it
  const Ogre::Vector3 Normal =
      OgreComp->EntityNode->getOrientation() * Ogre::Vector3::UNIT_Y;

  if (!ComputeSurfaceFacing(OgreComp->EntityNode->getPosition(),
                            Event.TargetPoint, Normal, &Facing->Forward)) {
    return;
  }

  FacingArrowComponent* Arrow =
      RegistryToUse->try_get<FacingArrowComponent>(Event.Entity);
  if (Arrow && Arrow->ArrowNode) {
    RenderSystem::GetInstance().RenderQueue->Enqueue(
        UpdateFacingArrowOrientationEvent(Arrow->ArrowNode, Facing->Forward,
                                          Normal));
  }
}

void ECSHelper::ValidateEntityMovement(TryMoveEntityEvent Event) {
  if (!RegistryToUse->valid(Event.Entity) || !Event.TryingPlayer) {
    return;
  }
  OwnershipComponent* OComp =
      RegistryToUse->try_get<OwnershipComponent>(Event.Entity);
  MeshComponent* MeshComp = RegistryToUse->try_get<MeshComponent>(Event.Entity);
  MovableComponent* MovComp =
      RegistryToUse->try_get<MovableComponent>(Event.Entity);
  if (!OComp || !MeshComp || !MovComp) {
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
    const auto Tiles = ResolveMoveTiles(MeshComp, Event.Position);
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
  MeshComponent* MeshComp = RegistryToUse->try_get<MeshComponent>(Event.Entity);
  MovableComponent* MovComp =
      RegistryToUse->try_get<MovableComponent>(Event.Entity);
  if (!OComp || !MeshComp || !MovComp) {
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
  const auto Tiles = ResolveMoveTiles(MeshComp, Event.Position);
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
    MeshComponent* MeshComp, Ogre::Vector3f DestinationWorldPos) {
  GlobeInterface* GInt = RenderSystem::GetInstance().GetGlobeInterface();
  const uint32_t GoalTile = GInt->FindTileAtWorldPosition(DestinationWorldPos);
  const uint32_t StartTile = GInt->FindTileAtWorldPosition(
      MeshComp->Entity->getParentSceneNode()->getPosition());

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
  Rs.RenderQueue->Enqueue(ChangeEntMaterialEvent(MeshComp->Entity, "WHITE"));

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
  // the scene node goes, taking the mesh and facing arrow attached to it, and
  // so does the entity. destroying only the render side used to leave the
  // entity behind with OgreComponent/MeshComponent pointing at freed Ogre
  // objects, which combat then read the next tick.
  //
  // a node that hasn't come back from the render side yet is null here. that
  // is fine: its answer arrives for an owner that no longer exists, and
  // ApplySceneNodeCreated destroys it then
  if (OgreComponent* OgreComp =
          RegistryToUse->try_get<OgreComponent>(Event.Entity)) {
    RenderSystem::GetInstance().RenderQueue->Enqueue(
        DestroyNodeEvent(OgreComp->EntityNode));
  }

  // anything still holding this handle (range caches, InCombatComponent's
  // Attacker, the selection) checks registry.valid() before using it
  RegistryToUse->destroy(Event.Entity);
}

void ECSHelper::UpdateAndColludeEntityRanges(EntitiesInRangeUpdateEvent Event) {
  auto RangeView = RegistryToUse->view<HealthComponent, OwnershipComponent,
                                       OgreComponent, RangeCacheComponent>();

  std::vector<entt::entity> RelevantEntities;
  entt::entity EntityOfInterest = FindEntityFromSceneNode(Event.OriginalNode);
  RangeCacheComponent* RangeCompToUpdate =
      RegistryToUse->try_get<RangeCacheComponent>(EntityOfInterest);
  OwnershipComponent* EntityOfInterestOwnership =
      RegistryToUse->try_get<OwnershipComponent>(EntityOfInterest);

  if (!RangeCompToUpdate || !EntityOfInterestOwnership) {
    return;
  }
  for (auto Entity : RangeView) {
    auto& Health = RangeView.get<HealthComponent>(Entity);
    auto& Ownership = RangeView.get<OwnershipComponent>(Entity);
    auto& Ogre = RangeView.get<OgreComponent>(Entity);
    auto& Range = RangeView.get<RangeCacheComponent>(Entity);

    if (!Event.EntitiesInRange.contains(Ogre.EntityNode)) {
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
  entt::entity EnttEnt = FindEntityFromOgreEntity(Notif.Entity);

  if (EnttEnt == entt::null) {
    return;
  }

  RangeCacheComponent* RangeComp =
      RegistryToUse->try_get<RangeCacheComponent>(EnttEnt);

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
      MeshComponent* EntInMeshComp =
          RegistryToUse->try_get<MeshComponent>(Entity);

      // if these are invalid, then let WorldManager throw them out
      if (!EntInRangeComp || !EntInMeshComp) {
        continue;
      }
      Rs.RenderQueue->Enqueue(RevalEntityRangeEvent(
          EntInMeshComp->Entity, FactoryQueue, EntInRangeComp->Range));
    }
    Rs.RenderQueue->Enqueue(
        RevalEntityRangeEvent(Notif.Entity, FactoryQueue, RangeComp->Range));
  }
}

OgreComponent ECSHelper::FindEntityFromSceneNodeName(std::string NodeName) {
  auto View = RegistryToUse->view<OgreComponent>();
  for (auto Entity : View) {
    OgreComponent EntComp = View.get<OgreComponent>(Entity);

    if (EntComp.NodeName == NodeName) {
      return EntComp;
    }
  }
  return OgreComponent(nullptr, "");
}

entt::entity ECSHelper::FindEntityFromSceneNode(Ogre::SceneNode* Node) {
  auto View = RegistryToUse->view<OgreComponent>();
  for (auto Entity : View) {
    OgreComponent EntComp = View.get<OgreComponent>(Entity);

    if (EntComp.EntityNode == Node) {
      return Entity;
    }
  }
  return entt::null;
}

entt::entity ECSHelper::FindEntityFromOgreEntity(Ogre::Entity* Ent) {
  auto View = RegistryToUse->view<MeshComponent>();
  for (auto Entity : View) {
    MeshComponent EntComp = View.get<MeshComponent>(Entity);

    if (EntComp.Entity == Ent) {
      return Entity;
    }
  }
  return entt::null;
}
