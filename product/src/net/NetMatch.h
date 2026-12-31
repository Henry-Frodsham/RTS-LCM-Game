// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "engine/core/ErrorReporter.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/net/Lockstep.h"
#include "sim/WorldManager.h"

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
  // machine's bundle for it hasn't come yet, and the game waits for it, or
  // the match has ended
  bool TryStep(WorldManager* World);

  // the match can't go on: the host left, a tick here failed, which puts
  // this machine out of step for good, or a tick's commands couldn't be read,
  // which would. the simulation stops, reported once
  bool Ended() const { return HasEnded; }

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
  bool HasEnded = false;
  int LocalPeer;

  void End(const std::string& Why);
  // every machine's commands for a ready tick, in (tick, player, sequence)
  // order, which is the same on every machine. nothing, with the match
  // ended, if any machine's can't be read: it comes to the same on every one
  std::optional<std::vector<QueuedCommand>> TakeCommands();
  uint64_t Now = 0;
  std::optional<uint64_t> LastHash;
};
