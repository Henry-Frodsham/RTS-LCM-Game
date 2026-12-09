// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <optional>

#include "ErrorReporter.h"
#include "EventBus.h"
#include "EventQueue.h"
#include "Lockstep.h"
#include "WorldManager.h"

// runs this machine's simulation in a match, on the world thread: in place of
// WorldManager::Step, the main loop calls TryStep for each tick due.
//
// the match's tick 0 is the first tick each machine runs with its globe, so
// the machines start level however long each took to build it. until then
// the simulation steps on its own, as it does offline. after, every tick
// takes this machine's commands from the inbox and sends them on Outgoing,
// and runs once every machine's commands for it have come in on Incoming
// (NetSession.h)
class NetMatch {
 public:
  NetMatch(const MatchSettings& Match, EventQueue* Incoming,
           EventQueue* Outgoing);

  // runs the next tick if it can, and says whether it did. false means a
  // machine's bundle for it hasn't come yet: the game waits for it
  bool TryStep(WorldManager* World);

  uint64_t TicksRun() const { return Now; }
  const Lockstep& State() const { return Step; }

 private:
  Lockstep Step;
  EventQueue* Incoming;
  EventQueue* Outgoing;
  EventBus Bus;
  ErrorReporter Reporter;

  bool Started = false;
  bool Scheduled = false;
  bool DesyncReported = false;
  uint64_t Now = 0;
  std::optional<uint64_t> LastHash;
};
