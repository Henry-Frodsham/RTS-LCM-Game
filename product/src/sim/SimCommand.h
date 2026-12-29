// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <algorithm>  // NOLINT(build/include_order)
#include <cstdint>    // NOLINT(build/include_order)
#include <map>        // NOLINT(build/include_order)
#include <mutex>      // NOLINT(build/include_order)
#include <tuple>      // NOLINT(build/include_order)
#include <utility>    // NOLINT(build/include_order)
#include <variant>    // NOLINT(build/include_order)
#include <vector>     // NOLINT(build/include_order)

#include "sim/ECSFactoryEvent.h"
#include "sim/WorldEvent.h"

// every command the simulation accepts, as plain data: entity ids, player
// ids and the simulation's own math, nothing that only means something in
// one process. this is the whole list. a command type not named here can't
// be queued, and ECSHelper::Apply won't compile until each one named here has
// a handler
using SimCommand =
    std::variant<SpawnCityCommand, SpawnUnitCommand, SpawnBlueprintCommand,
                 SelectAtCursorCommand, SelectInBoxCommand,
                 ClearSelectionCommand, CancelPathPreviewCommand,
                 MoveUnitCommand, PreviewPathCommand, DestroyEntityCommand,
                 FaceTowardsCommand, StartCityProjectCommand,
                 FundBuildingCommand, BuySharesCommand, BuildRoadCommand,
                 PreviewRoadCommand, FoundVillageCommand,
                 PreviewSettlementCommand>;

// the player a command is from. every command names one
inline int PlayerOf(const SimCommand& Command) {
  return std::visit([](const auto& C) { return C.PlayerId; }, Command);
}

// a command as the inbox holds it: stamped, when it was queued, with the
// tick that will apply it and its place among its player's commands
struct QueuedCommand {
  // counted from 0, one per CommandInbox::Take
  uint64_t Tick;
  int PlayerId;
  // counted from 0 for each player, across ticks
  uint32_t Sequence;
  SimCommand Command;
};

// the simulation's one inbox. any thread may queue a command; the world
// thread takes everything queued so far at the start of each tick
// (ECSHelper::ApplyQueuedCommands). a command queued while a tick is applying
// its commands waits for the next tick.
//
// a tick's commands are handed over sorted by (tick, player, sequence), not
// in the order they happened to reach the lock. each player's commands come
// from one thread, so their sequence is the order that player gave them in;
// across players, the order is fixed by id rather than by which instance
// thread got to the lock first. two peers running the same commands then
// apply them in the same order, which lockstep needs (plan section 5).
// locally every queued command is for the open tick; a peer's will arrive
// already stamped, and the tick leads the key for that.
//
// it replaced an EventQueue of std::functions that published each command
// on an EventBus, which cost a std::function and a std::any per command and
// held them in a form that couldn't be inspected, ordered or sent anywhere
class CommandInbox {
 public:
  void Enqueue(SimCommand Command) {
    std::lock_guard<std::mutex> Lock(Mutex);
    const int PlayerId = PlayerOf(Command);
    Pending.push_back(QueuedCommand{OpenTick, PlayerId,
                                    NextSequence[PlayerId]++,
                                    std::move(Command)});
  }

  // whether anything is waiting to be taken
  bool Empty() {
    std::lock_guard<std::mutex> Lock(Mutex);
    return Pending.empty();
  }

  // drops everything waiting and starts counting ticks and sequences again,
  // as a new inbox. the game these were given for is over, and nothing of it
  // is carried into the next
  void Clear() {
    std::lock_guard<std::mutex> Lock(Mutex);
    Pending.clear();
    OpenTick = 0;
    NextSequence.clear();
  }

  // closes the open tick and hands over its commands, sorted by (tick,
  // player, sequence). the next tick opens
  std::vector<QueuedCommand> Take() {
    std::vector<QueuedCommand> Taken;
    {
      std::lock_guard<std::mutex> Lock(Mutex);
      Taken.swap(Pending);
      ++OpenTick;
    }
    // no two share a player and a sequence, so the order is total
    std::sort(Taken.begin(), Taken.end(),
              [](const QueuedCommand& A, const QueuedCommand& B) {
                return std::tie(A.Tick, A.PlayerId, A.Sequence) <
                       std::tie(B.Tick, B.PlayerId, B.Sequence);
              });
    return Taken;
  }

 private:
  std::mutex Mutex;
  std::vector<QueuedCommand> Pending;
  uint64_t OpenTick = 0;
  // ordered, so nothing about the inbox depends on hash order
  std::map<int, uint32_t> NextSequence;
};
