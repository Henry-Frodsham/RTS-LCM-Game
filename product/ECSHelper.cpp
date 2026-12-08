// Copyright (c) 2025 Henry Frodsham
#include "ECSHelper.h"

#include <string>
#include <utility>

#include "EntityConstructionTemplates.h"
#include "UnitRenderEvent.h"

// helper class responsible for creating components
// however, doesnt manage or evaluate components
// (thats worldmanagers job)
ECSHelper::ECSHelper(entt::registry* Registry, ErrorReporter* Reporter,
                     SimulationLinks WorldLinks)
    : RegistryToUse(Registry),
      ParentReporter(Reporter),
      Links(std::move(WorldLinks)) {
  FactoryBus = new EventBus();
  FactoryQueue = new EventQueue(FactoryBus);

  // each spawn command is one handler, so an entity is never seen with only
  // some of its components - see EntityConstructionTemplates.h
  FactoryBus->Subscribe<SpawnCityCommand>(
      [this](const SpawnCityCommand& Command) { SpawnCity(Command); });
  FactoryBus->Subscribe<SpawnUnitCommand>(
      [this](const SpawnUnitCommand& Command) { SpawnUnit(Command); });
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

entt::entity ECSHelper::SpawnCity(const SpawnCityCommand& Command) {
  // no range check: a city has no range cache, and units notice it when
  // their own ranges are checked. the old creation chain asked for one
  // anyway, and it did nothing
  return EntityTemplates::BuildCity(RegistryToUse, Links.RenderQueue, Command);
}

entt::entity ECSHelper::SpawnUnit(const SpawnUnitCommand& Command) {
  const entt::entity Unit =
      EntityTemplates::BuildUnit(RegistryToUse, Links.RenderQueue, Command);
  // a new unit's range cache starts empty. asking now, rather than on the
  // next pass, means the answer can arrive as soon as the render side has
  // the unit
  IssueRangeRevalEvent(NotifyConsequentialEntityStateChange(Unit));
  return Unit;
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
    Links.RenderQueue->Enqueue(ChangeEntMaterialEvent(Event.Entity, "RED_UNIT"));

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

  if (!ComputeSurfaceFacing(Transform->Position, Event.TargetPoint,
                            Transform->Up, &Facing->Forward)) {
    return;
  }

  FacingArrowComponent* Arrow =
      RegistryToUse->try_get<FacingArrowComponent>(Event.Entity);
  if (Arrow) {
    Links.RenderQueue->Enqueue(
        UpdateFacingArrowOrientationEvent(Event.Entity, Facing->Forward,
                                          Transform->Up));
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
    Links.RenderQueue->Enqueue(
        UpdatePathPreviewEvent({}, false));

    RegistryToUse->emplace_or_replace<PathRequestComponent>(
        Event.Entity, GoalTile,
        Pathfinder::BeginSearch(*Links.CurrentGlobe(), StartTile, GoalTile));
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
      Pathfinder::BeginSearch(*Links.CurrentGlobe(), StartTile, GoalTile));
}

std::optional<std::pair<uint32_t, uint32_t>> ECSHelper::ResolveMoveTiles(
    const Vec3& StartWorldPos, const Vec3& DestinationWorldPos) {
  // no globe yet means no tiles to walk between. the callers then go no
  // further, so neither reaches the pathfinder without a globe
  const Globe* WorldGlobe = Links.CurrentGlobe();
  if (!WorldGlobe) {
    return std::nullopt;
  }
  const uint32_t GoalTile =
      WorldGlobe->FindTileAt(DestinationWorldPos - WorldGlobe->GetCenter());
  const uint32_t StartTile =
      WorldGlobe->FindTileAt(StartWorldPos - WorldGlobe->GetCenter());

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
  Links.RenderQueue->Enqueue(ChangeEntMaterialEvent(Event.Entity, "WHITE"));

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
  Links.RenderQueue->Enqueue(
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
      Links.RenderQueue->Enqueue(
          RevalEntityRangeEvent(Entity, FactoryQueue, EntInRangeComp->Range));
    }
    Links.RenderQueue->Enqueue(
        RevalEntityRangeEvent(Notif.Entity, FactoryQueue, RangeComp->Range));
  }
}
