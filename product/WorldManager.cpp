// Copyright (c) 2025 Henry Frodsham
#include "WorldManager.h"

#include <cmath>
#include <unordered_map>
#include <vector>

#include "OgreConversions.h"
#include "Pathfinder.h"
#include "Player.h"
#include "TransformComponent.h"

namespace {
// how long a unit keeps showing its health bar and facing arrow after it
// was last in a fight. long enough to read a bar that is being chipped away
// and to see which way an attacker is pointing, short enough that a quiet map
// is a clean one
constexpr float kCombatIndicatorSeconds = 3.f;

// how long a defender keeps facing the attacker that claimed it after that
// attacker's last landed hit. short, because it only has to outlast the gap
// between two ticks of a continuing assault - once an attacker really has
// disengaged the defender should be free for whoever is still on it
constexpr float kAttackerFacingHoldSeconds = 1.5f;
}  // namespace

WorldManager::WorldManager() {
  WorldBus = new EventBus();
  WorldQueue = new EventQueue(WorldBus);
  ECSReporter = new ErrorReporter();

  CompFactory = new ECSHelper(&Registry, ECSReporter);

  Evaluator = new EntityInteractionEvaluator();
  // dont subscribe to the CompFactory functions directly for initial entity
  // creation since it requires multiple steps so let templates handle that
  // subscribe using a lambda instead of std::bind since entity template
  // functions need the factory too
  WorldBus->Subscribe<CreateBasicWorldEntityEvent>(
      [this](const CreateBasicWorldEntityEvent& Event) {
        EntityTemplates::ConstructBasicEntity(CompFactory, Event);
      });

  WorldBus->Subscribe<CreateMeshWorldEntityEvent>(
      [this](const CreateMeshWorldEntityEvent& Event) {
        EntityTemplates::ConstructMeshEntity(CompFactory, Event);
      });

  WorldBus->Subscribe<ChangeEntityVisibilityEvent>(
      [this](const ChangeEntityVisibilityEvent& Event) {
        CompFactory->ChangeEntityVisibility(Event);
      });
}

void WorldManager::update(float DT) {
  ECSReporter->Dispatch();
  WorldQueue->Dispatch();
  CompFactory->FactoryQueue->Dispatch();
  EvaluateTickerComponents(DT);
  AdvancePathRequests();
  AdvancePathPreviewRequests();
  AdvanceMovingEntities(DT);
  TurnUnitsToFaceAttackers(DT);
  RefreshUnitIndicators(DT);
}

void WorldManager::AdvancePathRequests() {
  GlobeInterface* GInt = RenderSystem::GetInstance().GetGlobeInterface();
  const Globe* WorldGlobe = GInt->GetGlobe();

  auto View = Registry.view<PathRequestComponent, MovableComponent>();

  // requests can't be removed from the registry mid-view, so collect
  // resolved entities and remove their PathRequestComponent afterwards
  std::vector<entt::entity> Resolved;

  for (auto [Entity, Request, Mover] : View.each()) {
    const PathStatus Status =
        Pathfinder::Step(Request.Search, *WorldGlobe, Mover.MovableBiomes,
                         Pathfinder::kMaxExpansionsPerTick);

    if (Status == PathStatus::Found) {
      Mover.Path = Pathfinder::ReconstructPath(Request.Search);
      Resolved.push_back(Entity);
    } else if (Status == PathStatus::Failed) {
      ECSReporter->EnqueueError(
          ErrorDetail::CreateError(ErrorCode::PATH_DESTINATION_UNREACHABLE));
      Resolved.push_back(Entity);
    }
    // PathStatus::InProgress - leave the component for next tick's budget
  }

  for (entt::entity Entity : Resolved) {
    Registry.remove<PathRequestComponent>(Entity);
  }
}

void WorldManager::AdvancePathPreviewRequests() {
  GlobeInterface* GInt = RenderSystem::GetInstance().GetGlobeInterface();
  const Globe* WorldGlobe = GInt->GetGlobe();

  auto View = Registry.view<PathPreviewRequestComponent, MovableComponent,
                            TransformComponent, OwnershipComponent>();
  std::vector<entt::entity> Resolved;

  for (auto [Entity, Request, Mover, Transform, Ownership] : View.each()) {
    const PathStatus Status =
        Pathfinder::Step(Request.Search, *WorldGlobe, Mover.MovableBiomes,
                         Pathfinder::kMaxExpansionsPerTick);

    if (Status == PathStatus::Found) {
      Mover.PreviewPath = Pathfinder::ReconstructPath(Request.Search);
      Resolved.push_back(Entity);

      std::vector<Ogre::Vector3f> Points;
      Points.reserve(Mover.PreviewPath.size() + 1);
      Points.push_back(ToOgre(Transform.Position));
      for (uint32_t TileID : Mover.PreviewPath) {
        Points.push_back(GInt->GetWorldPositionForTile(TileID));
      }

      RenderSystem::GetInstance().RenderQueue->Enqueue(
          UpdatePathPreviewEvent(Points, true, Ownership.PlayerID));
    } else if (Status == PathStatus::Failed) {
      // unlike a real move, a preview that can't find a route is expected
      // and constant while dragging over water/mountains - no error report
      Mover.PreviewPath.clear();
      Resolved.push_back(Entity);
      RenderSystem::GetInstance().RenderQueue->Enqueue(
          UpdatePathPreviewEvent({}, false));
    }
    // PathStatus::InProgress - leave the component for next tick's budget
  }

  for (entt::entity Entity : Resolved) {
    Registry.remove<PathPreviewRequestComponent>(Entity);
  }
}

void WorldManager::AdvanceMovingEntities(float DT) {
  RenderSystem& Rs = RenderSystem::GetInstance();
  GlobeInterface* GInt = Rs.GetGlobeInterface();

  constexpr float kArrivalEpsilonSq = 1e-6f;

  auto View = Registry.view<MovableComponent, TransformComponent>();
  for (auto [Entity, Mover, Transform] : View.each()) {
    if (!Mover.IsMoving()) {
      continue;
    }

    FacingComponent* Facing = Registry.try_get<FacingComponent>(Entity);
    FacingArrowComponent* Arrow = Registry.try_get<FacingArrowComponent>(Entity);

    // the render side is only told the result. the walk itself happens on
    // the transform whether or not the scene node and mesh exist yet
    MeshComponent* MeshComp = Registry.try_get<MeshComponent>(Entity);
    Ogre::Entity* Mesh = MeshComp ? MeshComp->Entity : nullptr;

    float Budget = Mover.Speed * DT;

    while (Budget > 0.f && !Mover.Path.empty()) {
      const uint32_t NextTile = Mover.Path.front();
      const Vec3 TargetPos = ToSim(GInt->GetWorldPositionForTile(NextTile));
      const Vec3 Delta = TargetPos - Transform.Position;
      const float DistSq = Delta.SquaredLength();

      if (Facing && DistSq > kArrivalEpsilonSq) {
        // ComputeSurfaceFacing projects onto the tangent plane of the surface
        // the unit is standing on, so Forward stays a unit-length tangent
        // vector usable for the front-arc attack check, rather than a raw
        // chord direction
        if (ComputeSurfaceFacing(Transform.Position, TargetPos, Transform.Up,
                                 &Facing->Forward) &&
            Arrow) {
          Rs.RenderQueue->Enqueue(UpdateFacingArrowOrientationEvent(
              Arrow->ArrowNode, ToOgre(Facing->Forward),
              ToOgre(Transform.Up)));
        }
      }

      if (DistSq <= kArrivalEpsilonSq || std::sqrt(DistSq) <= Budget) {
        Transform.Position = TargetPos;
        Transform.Up = ToSim(GInt->GetWorldNormalForTile(NextTile));
        Budget -= std::sqrt(DistSq);
        Mover.Path.pop_front();
        if (Mesh) {
          Rs.RenderQueue->Enqueue(
              RotateEntToSurfaceNormalEvent(Mesh, ToOgre(Transform.Up)));
        }
      } else {
        Transform.Position += Delta * (Budget / std::sqrt(DistSq));
        Budget = 0.f;
      }
    }

    if (Mesh) {
      Rs.RenderQueue->Enqueue(
          SetEntPositionEvent(Mesh, ToOgre(Transform.Position)));

      CompFactory->FactoryQueue->Enqueue(
          NotifyConsequentialEntityStateChange(Mesh));
    }
  }
}

void WorldManager::EvaluateTickerComponents(float DT) {
  // Unit production
  std::unordered_map<int, std::vector<entt::entity>> PlayerProductionMap;

  auto View = Registry.view<ProducesUnitsComponent, OwnershipComponent>();

  for (auto [Entity, Produces, Ownership] : View.each()) {
    PlayerProductionMap[Ownership.PlayerID].push_back(Entity);
  }

  for (auto& [PlayerID, Entities] : PlayerProductionMap) {
    for (entt::entity Entity : Entities) {
      auto& Produces = View.get<ProducesUnitsComponent>(Entity);
      auto& Ownership = View.get<OwnershipComponent>(Entity);

      const float ProgressPerSecond = (Produces.NumPerMinute / 60.f) * 100.f;
      Ownership.GamePlayer->PlayerQueue->Enqueue(
          UpdateUnitProgressEvent(ProgressPerSecond * DT));
    }
  }

  // combat evaluation
  RenderSystem& Rs = RenderSystem::GetInstance();

  auto AttackView = Registry.view<HealthComponent, MeleeAttackComponent,
                                  RangeCacheComponent, TransformComponent>();

  // units killed this tick. they are destroyed only once the loop below has
  // finished: destroying one mid-loop removes its components by moving the
  // last component of each type into the freed slot, which can be the current
  // attacker's - leaving Range (and the set being walked), Attack, Health and
  // Transform below pointing at freed storage. it also shuffles the view under the
  // loop, so an attacker could be visited twice. until then a unit with no
  // health left counts as dead: it neither attacks nor is attacked again
  std::vector<entt::entity> Killed;

  for (auto Entity : AttackView) {
    auto& Range = AttackView.get<RangeCacheComponent>(Entity);
    auto& Attack = AttackView.get<MeleeAttackComponent>(Entity);
    auto& Health = AttackView.get<HealthComponent>(Entity);
    auto& Transform = AttackView.get<TransformComponent>(Entity);
    FacingComponent* Facing = Registry.try_get<FacingComponent>(Entity);

    if (Health.Health <= 0) {
      continue;  // killed earlier this tick
    }

    std::erase_if(Range.EntitiesInRange,
                  [&](entt::entity e) { return !Registry.valid(e); });

    for (auto EntInRange : Range.EntitiesInRange) {
      if (!Registry.valid(EntInRange)) {
        continue;
      }
      auto& EntHealth = Registry.get<HealthComponent>(EntInRange);
      const TransformComponent* EntTransform =
          Registry.try_get<TransformComponent>(EntInRange);
      if (EntHealth.Health <= 0) {
        continue;  // already killed this tick, see Killed above
      }

      // secondary front-arc check - RangeCacheComponent above still governs
      // what counts as "in range" for targeting; this additionally requires
      // the attacker to be facing roughly towards the target before any
      // damage lands. falls back to always-allow if the target has no
      // position or the attacker has no FacingComponent, so this can never
      // newly block an attack that would previously have landed
      // unconditionally
      if (Facing && EntTransform &&
          !IsTargetWithinFrontArc(Facing->Forward, Transform.Position,
                                  EntTransform->Position)) {
        continue;
      }

      try {
        Evaluator->ProcessAttackEvent(
            AttackEvent(Attack.Damage, &EntHealth.Health, DT));

        if (EntHealth.Health <= 0) {
          Killed.push_back(EntInRange);
        } else {
          // nothing is pushed to the render side from here any more. landing
          // a hit only opens the window during which these two are worth
          // showing indicators for - what those indicators then say is read
          // straight off HealthComponent by RefreshUnitIndicators, so there
          // is no second copy of anybody's health to keep in step.
          //
          // both sides, not just the one being hit: the attacker's facing is
          // exactly what a player needs to see while it is swinging, since
          // facing is what IsTargetWithinFrontArc above gates the hit on
          Registry.emplace_or_replace<InCombatComponent>(
              EntInRange, kCombatIndicatorSeconds);
          Registry.emplace_or_replace<InCombatComponent>(
              Entity, kCombatIndicatorSeconds);

          // and note who the defender should be turning on. the actual
          // turning is TurnUnitsToFaceAttackers' job - all that happens here
          // is deciding whether this attacker gets to claim it.
          //
          // only for a defender that can actually turn: a city has no
          // FacingComponent, so TurnUnitsToFaceAttackers never walks it, and
          // a claim recorded on one would sit there going stale forever
          if (Registry.all_of<FacingComponent>(EntInRange)) {
            AttackedByComponent* Engaged =
                Registry.try_get<AttackedByComponent>(EntInRange);
            const bool ExistingIsAlive =
                Engaged != nullptr && Registry.valid(Engaged->Attacker);

            if (ShouldFaceNewAttacker(Engaged, ExistingIsAlive)) {
              Registry.emplace_or_replace<AttackedByComponent>(
                  EntInRange, Entity, kAttackerFacingHoldSeconds);
            } else if (Engaged->Attacker == Entity) {
              // the attacker that already holds this defender is still on it,
              // so its claim is renewed rather than left to lapse
              Engaged->Remaining = kAttackerFacingHoldSeconds;
            }
          }
        }
      }

      catch (std::exception& e) {
        ECSReporter->EnqueueError(
            ErrorDetail::CreateError(ErrorCode::ATTACK_LOGIC_FAILED));
      }
    }
  }

  // each unit is in Killed at most once: it is skipped as soon as its health
  // runs out, so nothing can push it a second time
  for (entt::entity Dead : Killed) {
    // EntityNode is still null if the render side hasn't answered for this
    // unit yet. that's fine: the answer arrives for an owner that no longer
    // exists, and ECSHelper::ApplySceneNodeCreated destroys the node then
    if (const OgreComponent* DeadOgre = Registry.try_get<OgreComponent>(Dead)) {
      Rs.RenderQueue->Enqueue(DestroyNodeEvent(DeadOgre->EntityNode));
    }
    Registry.destroy(Dead);
  }
}

void WorldManager::RefreshUnitIndicators(float DT) {
  RenderSystem& Rs = RenderSystem::GetInstance();

  // age out the combat windows first, so a unit whose window closed this tick
  // is already gone by the time the snapshot below is built
  std::vector<entt::entity> Expired;
  auto CombatView = Registry.view<InCombatComponent>();
  for (auto [Entity, Combat] : CombatView.each()) {
    Combat.Remaining -= DT;
    if (Combat.Remaining <= 0.f) {
      Expired.push_back(Entity);
    }
  }
  for (entt::entity Entity : Expired) {
    Registry.remove<InCombatComponent>(Entity);
  }

  // health bars. the anchor is the top of the unit's mesh in world space,
  // which is where the bar wants to sit once it has been projected onto the
  // screen - measuring the mesh rather than guessing an offset is the one
  // thing the old billboard bar got right and is worth keeping
  std::vector<UnitIndicatorEntry> Snapshot;
  auto BarView =
      Registry.view<HealthComponent, TransformComponent, MeshComponent>();
  for (auto [Entity, Health, Transform, MeshComp] : BarView.each()) {
    if (!MeshComp.Entity || Health.MaxHealth <= 0.f) {
      continue;
    }

    const SelectedComponent* Selected =
        Registry.try_get<SelectedComponent>(Entity);
    const bool Fighting = Registry.all_of<InCombatComponent>(Entity);
    if (!Selected && !Fighting) {
      continue;
    }

    // the unit's node turns its local +Y onto the surface normal, so the top
    // of the mesh is UnitTop along Up from where the unit stands. the mesh's
    // height is the one thing still read off Ogre here
    const float UnitTop = MeshComp.Entity->getBoundingBox().getMaximum().y;
    const Ogre::Vector3 Anchor =
        ToOgre(Transform.Position + Transform.Up * UnitTop);

    // a unit that is both selected and in a fight is public - a fight is not
    // a secret, and it would be odd for the same bar to be private to one
    // player only while nobody happens to be hitting it
    const int Exclusive = Fighting ? 0 : Selected->PlayerID;

    Snapshot.emplace_back(Anchor, Health.Health / Health.MaxHealth, Exclusive);
  }

  // sent unconditionally, empty included - an empty snapshot is how the last
  // bar left on screen gets taken off it
  Rs.RenderQueue->Enqueue(SyncUnitIndicatorsEvent(std::move(Snapshot)));

  // facing arrows. these are real scene nodes rather than pooled screen
  // space panels, so unlike the bars they are only touched on a change -
  // FacingArrowComponent::Shown is what the render side was last told
  auto ArrowView = Registry.view<FacingArrowComponent>();
  for (auto [Entity, Arrow] : ArrowView.each()) {
    if (!Arrow.ArrowNode) {
      continue;
    }

    const bool ShouldShow = Registry.all_of<SelectedComponent>(Entity) ||
                            Registry.all_of<InCombatComponent>(Entity);
    if (ShouldShow == Arrow.Shown) {
      continue;
    }

    Arrow.Shown = ShouldShow;
    Rs.RenderQueue->Enqueue(
        ChangeFacingArrowVisibilityEvent(Arrow.ArrowNode, ShouldShow));
  }
}

void WorldManager::TurnUnitsToFaceAttackers(float DT) {
  RenderSystem& Rs = RenderSystem::GetInstance();

  // how nearly parallel two forward vectors have to be before the turn is
  // treated as having already happened. without it a defender under sustained
  // attack would push a render event every single tick to say it is still
  // pointing where it already points
  constexpr float kAlreadyFacingDot = 0.9999f;

  std::vector<entt::entity> Released;

  auto View = Registry.view<AttackedByComponent, FacingComponent,
                            TransformComponent>();
  for (auto [Entity, Engaged, Facing, Transform] : View.each()) {
    Engaged.Remaining -= DT;
    if (Engaged.Remaining <= 0.f || !Registry.valid(Engaged.Attacker)) {
      Released.push_back(Entity);
      continue;
    }

    // walking somewhere wins - see the note on this function in the header
    const MovableComponent* Mover =
        Registry.try_get<MovableComponent>(Entity);
    if (Mover && Mover->IsMoving()) {
      continue;
    }

    const TransformComponent* AttackerTransform =
        Registry.try_get<TransformComponent>(Engaged.Attacker);
    if (!AttackerTransform) {
      continue;
    }

    const Vec3 Previous = Facing.Forward;
    if (!ComputeSurfaceFacing(Transform.Position, AttackerTransform->Position,
                              Transform.Up, &Facing.Forward)) {
      continue;
    }

    if (Facing.Forward.Dot(Previous) > kAlreadyFacingDot) {
      continue;
    }

    FacingArrowComponent* Arrow =
        Registry.try_get<FacingArrowComponent>(Entity);
    if (Arrow && Arrow->ArrowNode) {
      Rs.RenderQueue->Enqueue(UpdateFacingArrowOrientationEvent(
          Arrow->ArrowNode, ToOgre(Facing.Forward), ToOgre(Transform.Up)));
    }
  }

  // removed after the walk rather than during it, the same way
  // RefreshUnitIndicators ages out its own window
  for (entt::entity Entity : Released) {
    Registry.remove<AttackedByComponent>(Entity);
  }
}
