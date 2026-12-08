// Copyright (c) 2025 Henry Frodsham
#include "WorldManager.h"

#include <cmath>
#include <unordered_map>
#include <vector>

#include "Player.h"
#include "Pathfinder.h"

namespace {
// cosine of the half-angle of the frontal arc an attacker must face a
// target within for an attack to land. 0.f = a 90 degree half-angle either
// side of Forward, i.e. the whole front hemisphere counts - tune (or turn
// into a damage curve instead of an all-or-nothing gate) once "units attack
// most effectively at the front" gets real balancing
constexpr float kFrontArcCosHalfAngle = 0.f;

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

// secondary check performed only at attack time, alongside (not instead of)
// RangeCacheComponent's sphere-based membership check - a target can be a
// valid, in-range enemy without being in front of the attacker
bool IsTargetWithinFrontArc(const Ogre::Vector3f& Forward,
                            const Ogre::Vector3& AttackerPos,
                            const Ogre::Vector3& TargetPos) {
  Ogre::Vector3 ToTarget = TargetPos - AttackerPos;
  if (ToTarget.squaredLength() < 1e-8f) {
    return true;
  }
  ToTarget.normalise();
  return Forward.dotProduct(ToTarget) >= kFrontArcCosHalfAngle;
}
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
  WorldBus->Subscribe<MoveEntityAlongSphericalEvent>(
      std::bind(&ECSHelper::MoveEntityAlongSpherical, CompFactory,
                std::placeholders::_1));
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
                            MeshComponent, OwnershipComponent>();
  std::vector<entt::entity> Resolved;

  for (auto [Entity, Request, Mover, MeshComp, Ownership] : View.each()) {
    const PathStatus Status =
        Pathfinder::Step(Request.Search, *WorldGlobe, Mover.MovableBiomes,
                         Pathfinder::kMaxExpansionsPerTick);

    if (Status == PathStatus::Found) {
      Mover.PreviewPath = Pathfinder::ReconstructPath(Request.Search);
      Resolved.push_back(Entity);

      std::vector<Ogre::Vector3f> Points;
      Points.reserve(Mover.PreviewPath.size() + 1);
      Points.push_back(MeshComp.Entity->getParentSceneNode()->getPosition());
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

  auto View = Registry.view<MovableComponent, MeshComponent>();
  for (auto [Entity, Mover, MeshComp] : View.each()) {
    if (!Mover.IsMoving() || !MeshComp.Entity) {
      continue;
    }

    Ogre::SceneNode* SN = MeshComp.Entity->getParentSceneNode();
    if (!SN) {
      continue;
    }

    FacingComponent* Facing = Registry.try_get<FacingComponent>(Entity);
    FacingArrowComponent* Arrow = Registry.try_get<FacingArrowComponent>(Entity);

    Ogre::Vector3 CurrentPos = SN->getPosition();
    float Budget = Mover.Speed * DT;

    while (Budget > 0.f && !Mover.Path.empty()) {
      const uint32_t NextTile = Mover.Path.front();
      const Ogre::Vector3 TargetPos = GInt->GetWorldPositionForTile(NextTile);
      const Ogre::Vector3 Delta = TargetPos - CurrentPos;
      const float DistSq = Delta.squaredLength();

      if (Facing && DistSq > kArrivalEpsilonSq) {
        // local +Y post-RotateEntityToSurfaceNormal is the surface normal.
        // ComputeSurfaceFacing projects onto its tangent plane so Forward
        // stays a unit-length tangent vector usable for the front-arc attack
        // check, rather than a raw chord direction
        const Ogre::Vector3 CurrentNormal =
            SN->getOrientation() * Ogre::Vector3::UNIT_Y;
        if (ComputeSurfaceFacing(CurrentPos, TargetPos, CurrentNormal,
                                 &Facing->Forward) &&
            Arrow) {
          Rs.RenderQueue->Enqueue(UpdateFacingArrowOrientationEvent(
              Arrow->ArrowNode, Facing->Forward, CurrentNormal));
        }
      }

      if (DistSq <= kArrivalEpsilonSq || std::sqrt(DistSq) <= Budget) {
        CurrentPos = TargetPos;
        Budget -= std::sqrt(DistSq);
        Mover.Path.pop_front();
        Rs.RenderQueue->Enqueue(RotateEntToSurfaceNormalEvent(
            MeshComp.Entity, GInt->GetWorldNormalForTile(NextTile)));
      } else {
        CurrentPos += Delta * (Budget / std::sqrt(DistSq));
        Budget = 0.f;
      }
    }

    Rs.RenderQueue->Enqueue(SetEntPositionEvent(MeshComp.Entity, CurrentPos));

    CompFactory->FactoryQueue->Enqueue(
        NotifyConsequentialEntityStateChange(MeshComp.Entity));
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
                                  RangeCacheComponent, OgreComponent>();

  // units killed this tick. they are destroyed only once the loop below has
  // finished: destroying one mid-loop removes its components by moving the
  // last component of each type into the freed slot, which can be the current
  // attacker's - leaving Range (and the set being walked), Attack, Health and
  // Ogre below pointing at freed storage. it also shuffles the view under the
  // loop, so an attacker could be visited twice. until then a unit with no
  // health left counts as dead: it neither attacks nor is attacked again
  std::vector<entt::entity> Killed;

  for (auto Entity : AttackView) {
    auto& Range = AttackView.get<RangeCacheComponent>(Entity);
    auto& Attack = AttackView.get<MeleeAttackComponent>(Entity);
    auto& Health = AttackView.get<HealthComponent>(Entity);
    auto& Ogre = AttackView.get<OgreComponent>(Entity);
    FacingComponent* Facing = Registry.try_get<FacingComponent>(Entity);

    if (Health.Health <= 0) {
      continue;  // killed earlier this tick
    }

    if (!Ogre.EntityNode) {
      ECSReporter->EnqueueError(
          ErrorDetail::CreateError(ErrorCode::ATTACK_LOGIC_EARLY));
    }

    std::erase_if(Range.EntitiesInRange,
                  [&](entt::entity e) { return !Registry.valid(e); });

    for (auto EntInRange : Range.EntitiesInRange) {
      if (!Registry.valid(EntInRange)) {
        continue;
      }
      auto& EntHealth = Registry.get<HealthComponent>(EntInRange);
      auto& EntOgre = Registry.get<OgreComponent>(EntInRange);
      if (EntHealth.Health <= 0) {
        continue;  // already killed this tick, see Killed above
      }

      if (!EntOgre.EntityNode) {
        ECSReporter->EnqueueError(
            ErrorDetail::CreateError(ErrorCode::ATTACK_LOGIC_EARLY));
      }

      // secondary front-arc check - RangeCacheComponent above still governs
      // what counts as "in range" for targeting; this additionally requires
      // the attacker to be facing roughly towards the target before any
      // damage lands. falls back to always-allow if either node is missing
      // or the attacker has no FacingComponent, so this can never newly
      // block an attack that would previously have landed unconditionally
      if (Facing && Ogre.EntityNode && EntOgre.EntityNode &&
          !IsTargetWithinFrontArc(Facing->Forward,
                                  Ogre.EntityNode->_getDerivedPosition(),
                                  EntOgre.EntityNode->_getDerivedPosition())) {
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
    Rs.RenderQueue->Enqueue(
        DestroyNodeEvent(Registry.get<OgreComponent>(Dead).EntityNode));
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
  auto BarView = Registry.view<HealthComponent, OgreComponent, MeshComponent>();
  for (auto [Entity, Health, OgreComp, MeshComp] : BarView.each()) {
    if (!OgreComp.EntityNode || !MeshComp.Entity || Health.MaxHealth <= 0.f) {
      continue;
    }

    const SelectedComponent* Selected =
        Registry.try_get<SelectedComponent>(Entity);
    const bool Fighting = Registry.all_of<InCombatComponent>(Entity);
    if (!Selected && !Fighting) {
      continue;
    }

    // local rather than derived transforms: a unit's node is a direct child
    // of the root, so the two are the same thing, and the local pair is a
    // plain read where _getDerivedPosition can walk up the tree recomputing
    // cached state - not something to do from this thread while the render
    // thread is drawing. same reads AdvanceMovingEntities already makes
    const float UnitTop = MeshComp.Entity->getBoundingBox().getMaximum().y;
    const Ogre::Vector3 Anchor =
        OgreComp.EntityNode->getPosition() +
        (OgreComp.EntityNode->getOrientation() *
         Ogre::Vector3(0.f, UnitTop, 0.f));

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
                            OgreComponent>();
  for (auto [Entity, Engaged, Facing, OgreComp] : View.each()) {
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

    const OgreComponent* AttackerOgre =
        Registry.try_get<OgreComponent>(Engaged.Attacker);
    if (!OgreComp.EntityNode || !AttackerOgre || !AttackerOgre->EntityNode) {
      continue;
    }

    const Ogre::Vector3 Normal =
        OgreComp.EntityNode->getOrientation() * Ogre::Vector3::UNIT_Y;

    const Ogre::Vector3f Previous = Facing.Forward;
    if (!ComputeSurfaceFacing(OgreComp.EntityNode->getPosition(),
                              AttackerOgre->EntityNode->getPosition(), Normal,
                              &Facing.Forward)) {
      continue;
    }

    if (Facing.Forward.dotProduct(Previous) > kAlreadyFacingDot) {
      continue;
    }

    FacingArrowComponent* Arrow =
        Registry.try_get<FacingArrowComponent>(Entity);
    if (Arrow && Arrow->ArrowNode) {
      Rs.RenderQueue->Enqueue(UpdateFacingArrowOrientationEvent(
          Arrow->ArrowNode, Facing.Forward, Normal));
    }
  }

  // removed after the walk rather than during it, the same way
  // RefreshUnitIndicators ages out its own window
  for (entt::entity Entity : Released) {
    Registry.remove<AttackedByComponent>(Entity);
  }
}
