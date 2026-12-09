// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <utility>
#include <vector>

#include "ECSHelper.h"
#include "EventBus.h"
#include "EventQueue.h"
#include "InstanceInboxEvent.h"
#include "SimulationLinks.h"

// stands in for a player's instance inbox (GameInstance::LocalQueue) in a
// test: the simulation sends it what it has for the player, and the test
// reads it back the way an instance would, by dispatching it
class TestPlayerInbox {
 public:
  TestPlayerInbox() {
    Bus.Subscribe<SelectionResultEvent>(
        [this](const SelectionResultEvent& Event) {
          Results.push_back(Event.Result);
        });
    Bus.Subscribe<UnitProgressEvent>(
        [this](const UnitProgressEvent& Event) {
          Progress += Event.Progress;
        });
  }
  TestPlayerInbox(const TestPlayerInbox&) = delete;
  TestPlayerInbox& operator=(const TestPlayerInbox&) = delete;

  // makes this PlayerId's inbox, as GameInstance's is when the overseer
  // builds the instance. applied straight away, along with anything already
  // queued on Factory
  void RegisterWith(ECSHelper* Factory, int PlayerId) {
    Factory->LinkInbox->Enqueue(RegisterPlayerInboxEvent(PlayerId, &Queue));
    Factory->ApplyQueuedCommands();
  }

  // the selection results that have arrived since the last call, oldest
  // first
  std::vector<SelectionResult> TakeSelectionResults() {
    Queue.Dispatch();
    return std::exchange(Results, {});
  }

  // the production that has arrived since the last call
  float TakeUnitProgress() {
    Queue.Dispatch();
    return std::exchange(Progress, 0.f);
  }

  // the queue itself, for a test that registers it by hand
  EventQueue* Inbox() { return &Queue; }

 private:
  EventBus Bus;
  EventQueue Queue{&Bus};
  std::vector<SelectionResult> Results;
  float Progress = 0.f;
};
