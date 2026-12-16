// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <entt/entt.hpp>
#include <functional>  // NOLINT(build/include_order)
#include <map>  // NOLINT(build/include_order)
#include <memory>  // NOLINT(build/include_order)
#include <utility>  // NOLINT(build/include_order)
#include <unordered_map>  // NOLINT(build/include_order)
#include <unordered_set>  // NOLINT(build/include_order)
#include <vector>  // NOLINT(build/include_order)

#include "sim/Caravans.h"
#include "sim/CityComponents.h"
#include "sim/ECSHelper.h"
#include "sim/Pathfinder.h"
#include "sim/EntityInteractionEvaluator.h"
#include "core/ErrorReporter.h"
#include "sim/SimClock.h"
#include "sim/SimulationLinks.h"
#include "sim/SpatialIndex.h"
#include "sim/UnitComponents.h"
#include "sim/WorldEvent.h"

// direct owner of the ECS registry, all game objects on the game map are stored
// here however game logic is delegated
class WorldManager {
  // declared first, so they outlive the factory, which uses both
  SimulationLinks Links;
  std::unique_ptr<ErrorReporter> ECSReporter;
  // all of the world objects are stored here
  entt::registry Registry;

 public:
  // the simulation reaches the renderer and the globe only through WorldLinks,
  // which it shares with its ECSHelper
  explicit WorldManager(SimulationLinks WorldLinks);

  // the path searches running, one per goal tile and movement mask, shared
  // by every unit sent there (AdvancePathRequests)
  using SearchKey = std::pair<uint32_t, BiomeMask>;
  using SearchMap = std::map<SearchKey, AStarState>;

  // runs one tick of the simulation, kSimTickSeconds long. the main loop
  // works out how many are due each frame (SimClock) and runs that many;
  // tests call it directly. anything a tick throws is reported here rather
  // than lost on the pool thread
  // false if the tick threw: it was reported and the rest of it skipped
  bool Step();

  // the same, but applying Commands, already in order, in place of what is
  // on the inbox: a tick in lockstep (Lockstep.h), whose commands are every
  // peer's. the inbox is left for the lockstep to take from
  bool Step(const std::vector<QueuedCommand>& Commands);

  // applies what is on the inbox now rather than at the next tick, and shows
  // the render side the selection that results. offline only: a match's
  // commands are every machine's, and must be applied on the tick they were
  // given for. a click or a box shows its selection a frame later rather
  // than up to a tick later. false if applying them threw (reported)
  bool ApplyCommandsNow();

  // the same for CompFactory->LocalQueue only: selections and previews,
  // which no other machine sees, so a match can apply them between ticks
  // too. false if applying them threw (reported)
  bool ApplyLocalCommands();

  // the simulation's one inbox is CompFactory->CommandQueue: every command
  // from another thread goes there, and Tick applies them first
  std::unique_ptr<ECSHelper> CompFactory;

  // the simulation's state, to read: for its hash (StateHash.h). world
  // thread only
  const entt::registry& GetRegistry() const { return Registry; }
  // and to change, for the stability sweep to fund its player (FuzzOrders)
  entt::registry& GetRegistry() { return Registry; }

 private:
  // what ApplyCommandsNow and ApplyLocalCommands run: Apply, then the
  // selection shown to the render side, with anything thrown reported
  bool ApplyBetweenTicks(const std::function<void()>& Apply);

  // what both Steps run: Tick, with anything it throws reported
  bool RunTick(const std::vector<QueuedCommand>* Commands);
  // one tick of the simulation. Commands are what it applies, or null for
  // what is on the inbox
  void Tick(float DT, const std::vector<QueuedCommand>* Commands = nullptr);

  EntityInteractionEvaluator Evaluator;

  // where every unit stood when ranges were last worked out, one index per
  // player id. refilled each tick by RefreshUnitRanges
  std::map<int, SpatialIndex> UnitIndexes;

  // works out, for every unit, which enemy units are within its range, and
  // stores the answer in its RangeCacheComponent for combat to read.
  //
  // done for every unit every tick, from the simulation's own positions.
  // it used to be a question sent to the render side (an Ogre sphere query)
  // whenever a unit spawned or moved, answered a frame or more later, and
  // only for the unit that moved and the units already in its cache - so a
  // unit standing still didn't notice an enemy walk up to it until that
  // enemy moved again
  void RefreshUnitRanges();

  void EvaluateTickerComponents(float DT);

  // advances any in-progress pathfinding searches, splitting a per-tick
  // expansion budget between them (see Pathfinder::ExpansionsPerSearch)
  void AdvancePathRequests();
  // tells the render side of the roads Laid, and the caravans' ways to be
  // found again if there are any
  void ShowRoads(const std::vector<RoadLaid>& Laid);
  SearchMap MoveSearches;
  SearchMap PreviewSearches;
  // how many ticks have stepped each kind's searches, for taking turns when
  // there are more than one tick's budget can step
  uint64_t MoveTurn = 0;
  uint64_t PreviewTurn = 0;
  // the ways between cities caravans weigh trips by, with a budget of their
  // own so trade can't slow anyone's move (RunCaravans)
  TripLengths Trips;
  // the roads' changes the ways in Trips were found with, which are found
  // again once there are more (RoadMap::Changes)
  uint64_t RoadChanges = 0;

  // same budget-limited stepping as AdvancePathRequests, but for hold-to-
  // preview drags (MovableComponent::PreviewPath) - stays silent on
  // PathStatus::Failed since a preview missing its tiles is a constant,
  // expected occurrence rather than a reportable error
  void AdvancePathPreviewRequests();

  // steps entities with an active MovableComponent path towards their next
  // waypoint by Speed * DT, popping waypoints as they're reached
  void AdvanceMovingEntities(float DT);

  // turns units that are under attack to look at whoever is hitting them.
  //
  // the first attacker to land a hit keeps the defender for as long as it
  // keeps hitting (see ShouldFaceNewAttacker) - a defender that spun towards
  // each new attacker in turn would never settle long enough to bring its
  // front arc to bear on any of them.
  //
  // a unit that is walking somewhere is left alone: AdvanceMovingEntities
  // owns Forward while a path is being followed, and two passes writing it
  // every tick would leave it pointing at neither
  void TurnUnitsToFaceAttackers(float DT);

  // decides which units should be showing a health bar and a facing arrow
  // this frame, and tells the render side.
  //
  // a unit shows its indicators while it is selected (SelectedComponent) or
  // has been in a fight in the last kCombatIndicatorSeconds
  // (InCombatComponent), and shows nothing the rest of the time. those
  // are the only two moments the information is worth the screen space, and
  // keeping the rule in one pass rather than spread across the places that
  // cause it is what stops a unit deselected mid fight losing the bar it
  // should still have.
  //
  // the bars go out as a single snapshot for the render side to pin to the
  // screen each frame; the arrows are per unit scene nodes, so those are
  // only touched when the answer for that unit actually changes
  void RefreshUnitIndicators(float DT);
};
