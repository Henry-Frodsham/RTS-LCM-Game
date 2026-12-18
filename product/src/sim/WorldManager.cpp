// Copyright (c) 2025 Henry Frodsham
#include "sim/WorldManager.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <exception>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/PerfZones.h"
#include "sim/CityHousing.h"
#include "sim/CityBuildings.h"
#include "sim/CityPopulation.h"
#include "sim/Caravans.h"
#include "sim/CityResources.h"
#include "sim/Pathfinder.h"
#include "sim/Roads.h"
#include "instance/Player.h"
#include "sim/TransformComponent.h"
#include "sim/UnitRenderEvent.h"
#include "sim/Villages.h"

namespace {
// how long a unit keeps showing its health bar and facing arrow after it
// was last in a fight. long enough to read a bar that is being chipped away
// and to see which way an attacker is pointing, short enough that a quiet map
// is a clean one
// the pieces a road's stretch is drawn in, so it follows the ground between
// its tiles
constexpr int kRoadSteps = 4;
constexpr float kCombatIndicatorSeconds = 3.f;

// how long a defender keeps facing the attacker that claimed it after that
// attacker's last landed hit. short, because it only has to outlast the gap
// between two ticks of a continuing assault - once an attacker really has
// disengaged the defender should be free for whoever is still on it
constexpr float kAttackerFacingHoldSeconds = 1.5f;

// steps the searches that requests of type Request wait on, a tick's worth,
// and calls Done(Entity, Mover, Path, Found) for each request whose route is
// now known or now known not to exist, removing the request after.
//
// requests for the same goal tile by units that walk the same ground share
// one search, kept in Searches across ticks until nobody waits on it
template <typename Request, typename DoneFn>
void AdvanceSearches(entt::registry& Registry, const Globe& G,
                     Pathfinder::RegionCache& Regions,
                     WorldManager::SearchMap* Searches, uint64_t* Turn,
                     DoneFn Done) {
  auto View = Registry.view<Request, MovableComponent>();
  const RoadMap* Roads = FindRoads(Registry);

  // which searches are still wanted, and from where. a unit that has been
  // given another order since stops counting towards its old one
  std::vector<entt::entity> Unreachable;
  std::set<WorldManager::SearchKey> Wanted;
  for (auto& [Key, Search] : *Searches) {
    Search.Waiting.clear();
  }
  for (auto [Entity, Req, Mover] : View.each()) {
    if (!Pathfinder::MayConnect(Regions.Get(G, Mover.MovableBiomes),
                                Req.StartTile, Req.GoalTile)) {
      Unreachable.push_back(Entity);
      continue;
    }
    const WorldManager::SearchKey Key{Req.GoalTile, Mover.MovableBiomes};
    auto [Found, New] = Searches->try_emplace(Key);
    if (New) {
      Found->second = Pathfinder::BeginSearch(G, Req.StartTile, Req.GoalTile);
    } else {
      Pathfinder::Want(Found->second, G, Mover.MovableBiomes, Req.StartTile,
                       Roads);
    }
    Wanted.insert(Key);
  }
  std::erase_if(*Searches, [&](const auto& Entry) {
    return !Wanted.count(Entry.first);
  });

  // the tick's budget holds however many searches there are: past
  // SearchesPerTick of them, they take turns, starting one further on each
  // tick, so none is left waiting for good. Turn counts only the ticks that
  // stepped something: a networked machine runs a different number of ticks
  // before the globe arrives, and those mustn't shift whose turn it is
  std::vector<AStarState*> Running;
  std::vector<BiomeMask> Masks;
  for (auto& [Key, Search] : *Searches) {
    if (!Search.Waiting.empty()) {
      Running.push_back(&Search);
      Masks.push_back(Key.second);
    }
  }
  std::vector<bool> Exhausted(Running.size(), false);
  if (!Running.empty()) {
    const int Budget = Pathfinder::ExpansionsPerSearch(Running.size());
    const size_t Stepped = Pathfinder::SearchesPerTick(Running.size());
    const size_t First = (*Turn)++ % Running.size();
    for (size_t i = 0; i < Stepped; ++i) {
      const size_t At = (First + i) % Running.size();
      Exhausted[At] = Pathfinder::Step(*Running[At], G, Masks[At], Budget,
                                      Roads) == PathStatus::Failed;
    }
  }

  std::vector<entt::entity> Resolved;
  for (const entt::entity Entity : Unreachable) {
    Done(Entity, View.template get<MovableComponent>(Entity),
         std::deque<uint32_t>(), false);
    Resolved.push_back(Entity);
  }
  for (auto [Entity, Req, Mover] : View.each()) {
    const auto Search = Searches->find({Req.GoalTile, Mover.MovableBiomes});
    if (Search == Searches->end()) {
      continue;  // unreachable, handled above
    }
    if (Pathfinder::Reached(Search->second, Req.StartTile)) {
      Done(Entity, Mover,
           Pathfinder::ReconstructPath(Search->second, Req.StartTile), true);
      Resolved.push_back(Entity);
      continue;
    }
    for (size_t i = 0; i < Running.size(); ++i) {
      if (Running[i] == &Search->second && Exhausted[i]) {
        Done(Entity, Mover, std::deque<uint32_t>(), false);
        Resolved.push_back(Entity);
      }
    }
  }
  for (const entt::entity Entity : Resolved) {
    Registry.remove<Request>(Entity);
  }
}
}  // namespace

WorldManager::WorldManager(SimulationLinks WorldLinks)
    : Links(std::move(WorldLinks)),
      ECSReporter(std::make_unique<ErrorReporter>()),
      CompFactory(
          std::make_unique<ECSHelper>(&Registry, ECSReporter.get(), Links)) {
  // read here, before the world thread exists, and the factory's own copy
  // from then on. without it the game runs, but nobody can place anything
  std::string Why;
  if (std::optional<EntityCatalogue> Blueprints =
          EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why)) {
    CompFactory->SetCatalogue(std::move(*Blueprints));
  } else {
    ECSReporter->Report(ErrorDetail::CreateError(
        ErrorCode::BLUEPRINTS_FAILED_LOAD, Why));
  }

  // what only this class holds of a game: the path searches under way and
  // the turns they take, which decide which search is stepped first and so
  // are part of the simulation's state (AdvanceSearches). a game played
  // after a clear then starts with the turns a new simulation starts with
  CompFactory->LinkBus->Subscribe<ClearWorldEvent>(
      [this](const ClearWorldEvent&) {
        MoveSearches.clear();
        PreviewSearches.clear();
        MoveTurn = 0;
        PreviewTurn = 0;
        UnitIndexes.clear();
      });
}

bool WorldManager::Step() { return RunTick(nullptr); }

bool WorldManager::Step(const std::vector<QueuedCommand>& Commands) {
  return RunTick(&Commands);
}

bool WorldManager::RunTick(const std::vector<QueuedCommand>* Commands) {
  // the tick runs on a pool thread, so anything thrown here would vanish
  // without a word. it is reported instead, and the next tick starts afresh.
  // whatever was left of the commands being applied when it threw is lost,
  // which in a match means this machine is out of step (NetMatch)
  bool Ran = true;
  try {
    Tick(kSimTickSeconds, Commands);
  } catch (const std::exception& e) {
    Ran = false;
    ECSReporter->Report(ErrorDetail::CreateError(
        ErrorCode::WORLD_TICK_FAILED,
        fmt::format("a simulation tick threw, and the rest of it was "
                    "skipped \n original error: {}",
                    e.what())));
  }
  // sent even after a tick that threw, so the render side's ticks stay in
  // step with the simulation's
  Links.RenderQueue->Enqueue(SimTickEndedEvent{});
  return Ran;
}

bool WorldManager::ApplyCommandsNow() {
  return ApplyBetweenTicks([this]() { CompFactory->ApplyQueuedCommands(); });
}

bool WorldManager::ApplyLocalCommands() {
  return ApplyBetweenTicks([this]() { CompFactory->ApplyLocalCommands(); });
}

bool WorldManager::ApplyBetweenTicks(const std::function<void()>& Apply) {
  // on a pool thread like a tick, so what it throws is reported the same way
  try {
    Apply();
    RefreshUnitIndicators(0.f);
  } catch (const std::exception& e) {
    ECSReporter->Report(ErrorDetail::CreateError(
        ErrorCode::WORLD_TICK_FAILED,
        fmt::format("applying commands between ticks threw, and the rest "
                    "were skipped \n original error: {}",
                    e.what())));
    return false;
  }
  return true;
}

void WorldManager::Tick(float DT, const std::vector<QueuedCommand>* Commands) {
  {
    PERF_ZONE("sim/ApplyCommands");
    if (Commands != nullptr) {
      CompFactory->ApplyCommands(*Commands);
    } else {
      CompFactory->ApplyQueuedCommands();
    }
  }
  // after spawns, so a unit placed this tick can fight in it, and before
  // combat, which only reads the ranges
  {
    PERF_ZONE("sim/RefreshUnitRanges");
    RefreshUnitRanges();
  }
  {
    PERF_ZONE("sim/Combat");
    EvaluateTickerComponents(DT);
  }
  {
    PERF_ZONE("sim/GrowCities");
    BindVillages(&Registry);
    GrowCities(&Registry);
  }
  {
    PERF_ZONE("sim/WorkBuildings");
    WorkBuildings(&Registry);
  }
  {
    PERF_ZONE("sim/Caravans");
    RunCaravans(&Registry, Links.RenderQueue, CompFactory->CurrentGlobe(),
                &CompFactory->PathRegions(), &Trips);
  }
  std::vector<RoadLaid> Laid;
  {
    PERF_ZONE("sim/CityProjects");
    for (const entt::entity Built : AdvanceCityProjects(&Registry, &Laid)) {
      CompFactory->RefreshCityZone(Built);
    }
  }
  {
    PERF_ZONE("sim/ShowRoads");
    ShowRoads(Laid);
  }
  {
    PERF_ZONE("sim/PathSearches");
    AdvancePathRequests();
    AdvancePathPreviewRequests();
  }
  {
    PERF_ZONE("sim/Movement");
    AdvanceMovingEntities(DT);
    TurnUnitsToFaceAttackers(DT);
  }
  {
    PERF_ZONE("sim/UnitIndicators");
    RefreshUnitIndicators(DT);
  }
  // last, so a player hears one total for the tick
  {
    PERF_ZONE("sim/SendToPlayers");
    CompFactory->SendUnitProgress();
    CompFactory->SendCityPopulations();
    CompFactory->SendCityResources();
    CompFactory->SendCityProjects();
    CompFactory->SendCityBuildings();
    CompFactory->SendCaravans();
    CompFactory->SendMoney();
  }
}

void WorldManager::ShowRoads(const std::vector<RoadLaid>& Laid) {
  const RoadMap* Roads = FindRoads(Registry);
  if (Roads == nullptr || Roads->Changes() == RoadChanges) {
    return;
  }
  // the ways found with the roads as they were are found again
  RoadChanges = Roads->Changes();
  Trips.Clear();
  const Globe* WorldGlobe = CompFactory->CurrentGlobe();
  if (WorldGlobe == nullptr) {
    return;
  }
  // drawn for the player whose city laid each, in the order they were laid
  std::map<int32_t, std::vector<std::vector<GroundPoint>>> Lines;
  for (const RoadLaid& Each : Laid) {
    const auto* Owner = Registry.try_get<OwnershipComponent>(Each.City);
    if (Owner == nullptr) continue;
    Lines[Owner->PlayerID].push_back(GroundLine(
        WorldGlobe->GetTileSurfacePosition(Each.Segment.From),
        WorldGlobe->GetTileSurfacePosition(Each.Segment.To), kRoadSteps,
        WorldGlobe));
  }
  for (auto& [Player, Stretches] : Lines) {
    Links.RenderQueue->Enqueue(RoadsLaidEvent(std::move(Stretches), Player));
  }
}

void WorldManager::AdvancePathRequests() {
  // a search is only ever started against a globe (ECSHelper::ResolveMoveTiles)
  // but there is nothing to step without one
  const Globe* WorldGlobe = CompFactory->CurrentGlobe();
  if (!WorldGlobe) {
    return;
  }
  AdvanceSearches<PathRequestComponent>(
      Registry, *WorldGlobe, CompFactory->PathRegions(), &MoveSearches,
      &MoveTurn,
      [this](entt::entity, MovableComponent& Mover,
             std::deque<uint32_t> Path, bool Found) {
        if (Found) {
          Mover.Path = std::move(Path);
        } else {
          ECSReporter->Report(ErrorDetail::CreateError(
              ErrorCode::PATH_DESTINATION_UNREACHABLE));
        }
      });
}

void WorldManager::AdvancePathPreviewRequests() {
  const Globe* WorldGlobe = CompFactory->CurrentGlobe();
  if (!WorldGlobe) {
    return;
  }
  // searches and a budget of their own rather than a cut of the real
  // searches', so however many previews a player drags can't slow anyone's
  // actual move
  AdvanceSearches<PathPreviewRequestComponent>(
      Registry, *WorldGlobe, CompFactory->PathRegions(), &PreviewSearches,
      &PreviewTurn,
      [this, WorldGlobe](entt::entity Entity, MovableComponent& Mover,
                         std::deque<uint32_t> Path, bool Found) {
        const int Owner = Registry.get<OwnershipComponent>(Entity).PlayerID;
        if (!Found) {
          // unlike a real move, a preview that can't find a route is
          // expected and constant while dragging over water/mountains - no
          // error report
          Mover.PreviewPath.clear();
          Links.RenderQueue->Enqueue(UpdatePathPreviewEvent({}, false, Owner));
          return;
        }
        Mover.PreviewPath = std::move(Path);
        std::vector<Vec3> Points;
        Points.reserve(Mover.PreviewPath.size() + 1);
        Points.push_back(Registry.get<TransformComponent>(Entity).Position);
        for (uint32_t TileID : Mover.PreviewPath) {
          Points.push_back(WorldGlobe->GetTileSurfacePosition(TileID));
        }
        Links.RenderQueue->Enqueue(UpdatePathPreviewEvent(Points, true, Owner));
      });
}

void WorldManager::AdvanceMovingEntities(float DT) {
  // a path is made of the globe's tiles, so no globe means nothing is moving
  const Globe* WorldGlobe = CompFactory->CurrentGlobe();
  if (!WorldGlobe) {
    return;
  }

  constexpr float kArrivalEpsilonSq = 1e-6f;
  const RoadMap* Roads = FindRoads(Registry);

  auto View = Registry.view<MovableComponent, TransformComponent>();
  for (auto [Entity, Mover, Transform] : View.each()) {
    if (!Mover.IsMoving()) {
      continue;
    }

    FacingComponent* Facing = Registry.try_get<FacingComponent>(Entity);
    FacingArrowComponent* Arrow =
        Registry.try_get<FacingArrowComponent>(Entity);

    // the walk happens on the transform. the render side is only told the
    // result, and ignores it for a unit whose objects it hasn't made yet.
    // Budget is distance at a travel cost of 1; a step into slow ground uses
    // it up that many times faster
    float Budget = Mover.Speed * DT;

    while (Budget > 0.f && !Mover.Path.empty()) {
      const uint32_t NextTile = Mover.Path.front();
      const Vec3 TargetPos = WorldGlobe->GetTileSurfacePosition(NextTile);
      const Vec3 Delta = TargetPos - Transform.Position;
      const float DistSq = Delta.SquaredLength();
      const float Cost = TravelCost(
          WorldGlobe->GetTile(NextTile).GetBiome(),
          Roads != nullptr && Roads->Has(NextTile));

      if (DistSq > kArrivalEpsilonSq) {
        // ComputeSurfaceFacing projects onto the tangent plane of the surface
        // the unit is standing on, so Forward stays a unit-length tangent
        // vector usable for the front-arc attack check, rather than a raw
        // chord direction. a mover with no FacingComponent still has its
        // mesh turned to face the way it goes
        Vec3 Heading;
        Vec3* Forward = Facing ? &Facing->Forward : &Heading;
        if (ComputeSurfaceFacing(Transform.Position, TargetPos, Transform.Up,
                                 Forward)) {
          if (Arrow) {
            Links.RenderQueue->Enqueue(UpdateFacingArrowOrientationEvent(
                Entity, *Forward, Transform.Up));
          }
          Links.RenderQueue->Enqueue(
              FaceEntityEvent(Entity, *Forward, Transform.Up));
        }
      }

      if (DistSq <= kArrivalEpsilonSq || std::sqrt(DistSq) * Cost <= Budget) {
        Transform.Position = TargetPos;
        Transform.Up = WorldGlobe->GetTileSurfaceNormal(NextTile);
        Budget -= std::sqrt(DistSq) * Cost;
        Mover.Path.pop_front();
        Links.RenderQueue->Enqueue(
            RotateEntToSurfaceNormalEvent(Entity, Transform.Up));
      } else {
        Transform.Position += Delta * (Budget / (std::sqrt(DistSq) * Cost));
        Budget = 0.f;
      }
    }

    Links.RenderQueue->Enqueue(SetEntPositionEvent(Entity, Transform.Position));
  }
}

void WorldManager::RefreshUnitRanges() {
  // the same units the render-side check used to count: ones that can fight
  // and be fought. a city has no health or range, so it is neither
  auto Units = Registry.view<HealthComponent, OwnershipComponent,
                             RangeCacheComponent, TransformComponent>();

  // a cell as wide as the longest range keeps every query to the 27 cells
  // around the unit asking
  float LongestRange = 0.f;
  for (auto [Entity, Health, Ownership, Range, Transform] : Units.each()) {
    LongestRange = std::max(LongestRange, Range.Range);
  }
  // one index per player, so a unit only searches the units it could fight.
  // with one index for everyone, a unit in an army found almost the whole
  // army on every query and threw it away, which took most of a tick
  for (auto& [Player, Index] : UnitIndexes) {
    Index.Reset(LongestRange);
  }
  for (auto [Entity, Health, Ownership, Range, Transform] : Units.each()) {
    UnitIndexes.try_emplace(Ownership.PlayerID, LongestRange)
        .first->second.Insert(Entity, Transform.Position);
  }
  // players with no units left are dropped, so the map can't grow
  std::erase_if(UnitIndexes,
                [](const auto& Entry) { return Entry.second.Size() == 0; });

  // measured between the units' positions. the Ogre query measured to the
  // edge of the other unit's bounding box, which for a mesh standing at an
  // angle on the globe reached a little further in some directions than
  // others
  std::vector<entt::entity> Near;
  for (auto [Entity, Health, Ownership, Range, Transform] : Units.each()) {
    Range.EntitiesInRange.clear();
    for (const auto& [Player, Index] : UnitIndexes) {
      if (Player == Ownership.PlayerID) {
        continue;
      }
      Index.QueryRadius(Transform.Position, Range.Range, &Near);
      Range.EntitiesInRange.insert(Range.EntitiesInRange.end(), Near.begin(),
                                   Near.end());
    }
    // each unit is in one player's index, so there are no repeats. the
    // order (the players', then each index's) is the same on every machine.
    // sorting it was most of a tick in a battle, where a unit has hundreds
    // of enemies in range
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

      const float ProgressPerSecond = (Produces.NumPerMinute / 60.f) * 100.f;
      CompFactory->PostUnitProgress(PlayerID, ProgressPerSecond * DT);
    }
  }

  // combat evaluation

  auto AttackView = Registry.view<HealthComponent, MeleeAttackComponent,
                                  RangeCacheComponent, TransformComponent>();

  // units killed this tick. they are destroyed only once the loop below has
  // finished: destroying one mid-loop removes its components by moving the
  // last component of each type into the freed slot, which can be the current
  // attacker's - leaving Range (and the set being walked), Attack, Health and
  // Transform below pointing at freed storage. it also shuffles the view
  // under the loop, so an attacker could be visited twice. until then a unit
  // with no health left counts as dead: it neither attacks nor is attacked
  // again
  std::vector<entt::entity> Killed;

  // the pools, looked up once: the loop below reads them for every pair of
  // attacker and target, hundreds of thousands of times a tick in a battle,
  // and finding a pool by type was a large share of that
  auto& Healths = Registry.storage<HealthComponent>();
  auto& Transforms = Registry.storage<TransformComponent>();
  auto& Facings = Registry.storage<FacingComponent>();
  auto& Combats = Registry.storage<InCombatComponent>();
  auto& Engagements = Registry.storage<AttackedByComponent>();

  // a unit hit by hundreds of attackers is marked hundreds of times a tick,
  // so the window is reset in place rather than the component replaced
  const auto MarkInCombat = [this, &Combats](entt::entity Unit) {
    if (Combats.contains(Unit)) {
      Combats.get(Unit).Remaining = kCombatIndicatorSeconds;
    } else {
      Registry.emplace<InCombatComponent>(Unit, kCombatIndicatorSeconds);
    }
  };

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

    // whether a hit landed that didn't kill, which puts the attacker in the
    // fight too. marked once after its swings rather than on every hit
    bool Fought = false;
    // nothing is destroyed until the loop is over (see Killed), so every
    // unit left in range is still valid
    for (auto EntInRange : Range.EntitiesInRange) {
      auto& EntHealth = Healths.get(EntInRange);
      const TransformComponent* EntTransform =
          Transforms.contains(EntInRange) ? &Transforms.get(EntInRange)
                                          : nullptr;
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
        Evaluator.ProcessAttackEvent(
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
          MarkInCombat(EntInRange);
          Fought = true;

          // and note who the defender should be turning on. the actual
          // turning is TurnUnitsToFaceAttackers' job - all that happens here
          // is deciding whether this attacker gets to claim it.
          //
          // only for a defender that can actually turn: a city has no
          // FacingComponent, so TurnUnitsToFaceAttackers never walks it, and
          // a claim recorded on one would sit there going stale forever
          if (Facings.contains(EntInRange)) {
            AttackedByComponent* Engaged =
                Engagements.contains(EntInRange) ? &Engagements.get(EntInRange)
                                                 : nullptr;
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
        ECSReporter->Report(
            ErrorDetail::CreateError(ErrorCode::ATTACK_LOGIC_FAILED));
      }
    }
    if (Fought) {
      MarkInCombat(Entity);
    }
  }

  // each unit is in Killed at most once: it is skipped as soon as its health
  // runs out, so nothing can push it a second time
  for (entt::entity Dead : Killed) {
    // the same way an ordered destroy goes, which also tells whoever had it
    // selected
    CompFactory->DestroyEntity(Dead);
  }
}

void WorldManager::RefreshUnitIndicators(float DT) {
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

  // health bars. each entry says where the unit stands; the render side pins
  // the bar to the top of the unit's mesh from there (see
  // RenderSystem::SyncUnitIndicators)
  std::vector<UnitIndicatorEntry> Snapshot;
  auto BarView = Registry.view<HealthComponent, TransformComponent>();
  for (auto [Entity, Health, Transform] : BarView.each()) {
    if (Health.MaxHealth <= 0.f) {
      continue;
    }

    const SelectedComponent* Selected =
        Registry.try_get<SelectedComponent>(Entity);
    const bool Fighting = Registry.all_of<InCombatComponent>(Entity);
    if (!Selected && !Fighting) {
      continue;
    }


    // a unit that is both selected and in a fight is public - a fight is not
    // a secret, and it would be odd for the same bar to be private to one
    // player only while nobody happens to be hitting it
    const int Exclusive = Fighting ? 0 : Selected->PlayerID;

    const SelectableComponent* Shape =
        Registry.try_get<SelectableComponent>(Entity);
    Snapshot.emplace_back(Entity, Transform.Position, Transform.Up,
                          Health.Health / Health.MaxHealth, Exclusive,
                          Shape ? Shape->Height : 0.f);
  }

  // sent unconditionally, empty included - an empty snapshot is how the last
  // bar left on screen gets taken off it
  Links.RenderQueue->Enqueue(SyncUnitIndicatorsEvent(std::move(Snapshot)));
  Links.RenderQueue->Enqueue(SyncUnitBannersEvent(BannersIn(Registry)));

  // facing arrows. these are real scene nodes rather than pooled screen
  // space panels, so unlike the bars they are only touched on a change -
  // FacingArrowComponent::Shown is what the render side was last told
  auto ArrowView = Registry.view<FacingArrowComponent>();
  for (auto [Entity, Arrow] : ArrowView.each()) {
    const bool ShouldShow = Registry.all_of<SelectedComponent>(Entity) ||
                            Registry.all_of<InCombatComponent>(Entity);
    if (ShouldShow == Arrow.Shown) {
      continue;
    }

    Arrow.Shown = ShouldShow;
    Links.RenderQueue->Enqueue(
        ChangeFacingArrowVisibilityEvent(Entity, ShouldShow));
  }
}

void WorldManager::TurnUnitsToFaceAttackers(float DT) {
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
    if (Arrow) {
      Links.RenderQueue->Enqueue(UpdateFacingArrowOrientationEvent(
          Entity, Facing.Forward, Transform.Up));
    }
  }

  // removed after the walk rather than during it, the same way
  // RefreshUnitIndicators ages out its own window
  for (entt::entity Entity : Released) {
    Registry.remove<AttackedByComponent>(Entity);
  }
}
