// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <optional>
#include <utility>
#include <vector>

#include "sim/ECSHelper.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "sim/InstanceInboxEvent.h"
#include "sim/SimulationLinks.h"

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
    Bus.Subscribe<CityPopulationEvent>(
        [this](const CityPopulationEvent& Event) {
          Populations.push_back(Event.Heads);
          Capacities.push_back(Event.Capacity);
          Met.push_back(Event.Met);
          PopulationEvents.push_back(Event);
        });
    Bus.Subscribe<MoneyEvent>(
        [this](const MoneyEvent& Event) {
          Money.push_back(Event.Money);
          Trends.push_back(Event.Trend);
        });
    Bus.Subscribe<CityBuildingsEvent>([this](const CityBuildingsEvent& Event) {
      Buildings.push_back(Event);
    });
    Bus.Subscribe<CityProjectsEvent>(
        [this](const CityProjectsEvent& Event) { Projects.push_back(Event); });
    Bus.Subscribe<CityResourcesEvent>(
        [this](const CityResourcesEvent& Event) {
          Markets.push_back(Event.Market);
        });
    Bus.Subscribe<CaravanEvent>([this](const CaravanEvent& Event) {
      Caravans.push_back(Event.Caravan);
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
  // queued on Factory, and hands back the selection results that arrived
  // with it: whatever was held for the player, or with nothing held, the
  // one result every new inbox is greeted with (their selection and wheel
  // options as they stand). the inbox is empty afterwards
  std::vector<SelectionResult> RegisterWith(ECSHelper* Factory, int PlayerId) {
    Factory->LinkInbox->Enqueue(RegisterPlayerInboxEvent(PlayerId, &Queue));
    Factory->ApplyQueuedCommands();
    return TakeSelectionResults();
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

  // the populations of the player's tab city sent since the last call,
  // oldest first
  // the whole of each CityPopulationEvent, oldest first
  std::vector<CityPopulationEvent> TakePopulationEvents() {
    Queue.Dispatch();
    return std::exchange(PopulationEvents, {});
  }
  std::vector<ClassCounts> TakePopulations() {
    Queue.Dispatch();
    return std::exchange(Populations, {});
  }

  // the capacities sent alongside TakePopulations', oldest first
  std::vector<int32_t> TakeCapacities() {
    Queue.Dispatch();
    return std::exchange(Capacities, {});
  }
  // the shares of needs met sent alongside TakePopulations', oldest first
  std::vector<ClassCounts> TakeMet() {
    Queue.Dispatch();
    return std::exchange(Met, {});
  }

  // the player's money as sent since the last call, oldest first
  std::vector<int64_t> TakeMoney() {
    Queue.Dispatch();
    Trends.clear();
    return std::exchange(Money, {});
  }
  // and each one's trend, without the money
  std::vector<int64_t> TakeTrends() {
    Queue.Dispatch();
    Money.clear();
    return std::exchange(Trends, {});
  }

  // the jobs of the player's tab city sent since the last call
  std::vector<CityBuildingsEvent> TakeBuildings() {
    Queue.Dispatch();
    return std::exchange(Buildings, {});
  }

  // the projects of the player's tab city sent since the last call
  std::vector<CityProjectsEvent> TakeProjects() {
    Queue.Dispatch();
    return std::exchange(Projects, {});
  }

  // the stocks of the player's tab city sent since the last call, oldest
  // first
  std::vector<MarketReport> TakeMarkets() {
    Queue.Dispatch();
    return std::exchange(Markets, {});
  }

  // the player's selected caravans sent since the last call, oldest first
  std::vector<std::optional<CaravanReport>> TakeCaravans() {
    Queue.Dispatch();
    return std::exchange(Caravans, {});
  }

  // the queue itself, for a test that registers it by hand
  EventQueue* Inbox() { return &Queue; }

 private:
  EventBus Bus;
  EventQueue Queue{&Bus};
  std::vector<SelectionResult> Results;
  float Progress = 0.f;
  std::vector<ClassCounts> Populations;
  std::vector<MarketReport> Markets;
  std::vector<std::optional<CaravanReport>> Caravans;
  std::vector<int32_t> Capacities;
  std::vector<ClassCounts> Met;
  std::vector<CityPopulationEvent> PopulationEvents;
  std::vector<int64_t> Money;
  std::vector<int64_t> Trends;
  std::vector<CityProjectsEvent> Projects;
  std::vector<CityBuildingsEvent> Buildings;
};
