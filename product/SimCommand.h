// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <mutex>    // NOLINT(build/include_order)
#include <utility>  // NOLINT(build/include_order)
#include <variant>  // NOLINT(build/include_order)
#include <vector>   // NOLINT(build/include_order)

#include "ECSFactoryEvent.h"
#include "WorldEvent.h"

// every command the simulation accepts, as plain data: entity ids, player
// ids and the simulation's own math, nothing that only means something in
// one process. this is the whole list. a command type not named here can't
// be queued, and ECSHelper::Apply won't compile until each one named here has
// a handler
using SimCommand =
    std::variant<SpawnCityCommand, SpawnUnitCommand, SelectAtCursorCommand,
                 SelectInBoxCommand, ClearSelectionCommand,
                 CancelPathPreviewCommand, MoveUnitCommand, PreviewPathCommand,
                 DestroyEntityCommand>;

// the simulation's one inbox. any thread may queue a command; the world
// thread takes everything queued so far at the start of each tick
// (ECSHelper::ApplyQueuedCommands). a command queued while a tick is applying
// its commands waits for the next tick.
//
// it replaces an EventQueue of std::functions that published each command on
// an EventBus, which cost a std::function and a std::any per command and
// held them in a form that couldn't be inspected, ordered or sent anywhere
class CommandInbox {
 public:
  void Enqueue(SimCommand Command) {
    std::lock_guard<std::mutex> Lock(Mutex);
    Pending.push_back(std::move(Command));
  }

  // everything queued since the last call, oldest first
  std::vector<SimCommand> Take() {
    std::lock_guard<std::mutex> Lock(Mutex);
    std::vector<SimCommand> Taken;
    Taken.swap(Pending);
    return Taken;
  }

 private:
  std::mutex Mutex;
  std::vector<SimCommand> Pending;
};
