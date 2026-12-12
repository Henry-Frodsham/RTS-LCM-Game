// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "sim/CityHousing.h"
#include "sim/CityBuildings.h"
#include "sim/CityPopulation.h"
#include "sim/CityResources.h"
#include "sim/CursorRay.h"
#include "sim/Globe.h"
#include "sim/WorldEvent.h"

// what other threads send an instance on its one inbox
// (GameInstance::LocalQueue) about the world, as data. GameInstance hands
// each to the class that acts on it, on the instance's own thread

// what the simulation made of one of this player's select commands, or of a
// unit in their selection dying (see SelectionResult). sent by the world
// thread, in the order it handled them
struct SelectionResultEvent {
  SelectionResult Result;
  explicit SelectionResultEvent(SelectionResult R) : Result(std::move(R)) {}
};

// unit production the player's cities made in one tick. sent by the world
// thread at the end of each tick that made any
struct UnitProgressEvent {
  float Progress;
  explicit UnitProgressEvent(float Amount) : Progress(Amount) {}
};

// the people in the city on the player's management tab (SelectionResult::
// City), by class, the most its housing holds, and the share of each class's
// needs met (CityPopulationComponent::Met). sent by the world thread at the
// end of a tick when they differ from the last the player was sent
// Living, Income and Savings are as CityPopulationComponent has them, but
// Savings in whole coins a head
struct CityPopulationEvent {
  ClassCounts Heads;
  int32_t Capacity;
  ClassCounts Met;
  ClassCounts Living{};
  ClassCounts Income{};
  ClassCounts Savings{};
  explicit CityPopulationEvent(const ClassCounts& Counts,
                               int32_t Most = kNoCapacity,
                               const ClassCounts& Shares = AllMet())
      : Heads(Counts), Capacity(Most), Met(Shares) {}
  bool operator==(const CityPopulationEvent&) const = default;
};

// the player's money (Treasury.h), sent by the world thread at the end of a
// tick when it differs from the last they were sent, and Trend: what their
// cities made them a minute on their last turns, below none for a loss
struct MoneyEvent {
  int64_t Money;
  int64_t Trend;
  explicit MoneyEvent(int64_t Amount, int64_t Gaining = 0)
      : Money(Amount), Trend(Gaining) {}
  bool operator==(const MoneyEvent&) const = default;
};

// the same city's market: its stock, supply, demand and price of each
// resource, sent as its people are
struct CityResourcesEvent {
  MarketReport Market;
  explicit CityResourcesEvent(const MarketReport& Report) : Market(Report) {}
  bool operator==(const CityResourcesEvent&) const = default;
};

// the same city's buildings, each by its label, with its level, the heads
// it employs at that level and how many work it, each class's heads with no
// job, and the security its workers keep. sent as its people are
// one holder of a building and what they paid for it: "State", or a class
// of a city, "Nobles of Sargot"
struct OwnerShare {
  std::string Holder;
  int64_t Paid;
  bool operator==(const OwnerShare&) const = default;
};

// Profit is in whole coins a minute, StateShare the percent of it its
// city's owner owns, Owners each holder of it, a holder once, Cost what
// funding a level of it costs: none if it can't be funded, and BuyPrice
// what buying out its private owners costs: none with none
struct BuildingReport {
  std::string Label;
  int32_t Level;
  int32_t Places;
  int32_t Filled;
  std::string Name;
  int32_t Profit = 0;
  int32_t StateShare = 100;
  int64_t Cost = 0;
  int64_t BuyPrice = 0;
  // what it sold its goods for a minute, as Profit is
  int32_t Revenue = 0;
  std::vector<OwnerShare> Owners;
  bool operator==(const BuildingReport&) const = default;
};
// one of a city's problems (FindProblems), its job or class and its good
// by label: either empty where the problem has none
struct ProblemReport {
  ProblemKind Kind;
  std::string Subject;
  std::string Good;
  int32_t Amount;
  bool operator==(const ProblemReport&) const = default;
};
struct CityBuildingsEvent {
  std::vector<BuildingReport> Buildings;
  ClassCounts Idle;
  int32_t Security;
  // what an employed head of each class is paid a minute, in hundredths
  ClassCounts Wages{};
  // its worst problems, worst first
  std::vector<ProblemReport> Problems;
  CityBuildingsEvent(std::vector<BuildingReport> Reports,
                     const ClassCounts& Jobless, int32_t Kept)
      : Buildings(std::move(Reports)), Idle(Jobless), Security(Kept) {}
  bool operator==(const CityBuildingsEvent&) const = default;
};

// what the same city can build, and how far it is with the project under
// way: Active indexes Projects, or is -1 for none, and Percent is 0 to 100.
// Goods names what the projects' materials index. sent as its people are
struct CityProjectsEvent {
  std::vector<CityProjectSpec> Projects;
  int32_t Active;
  int32_t Percent;
  std::vector<ResourceSpec> Goods;
  CityProjectsEvent(std::vector<CityProjectSpec> Available, int32_t Under,
                    int32_t Done)
      : Projects(std::move(Available)), Active(Under), Percent(Done) {}
  bool operator==(const CityProjectsEvent&) const = default;
};

// the player's camera as the render side last drew it, and the globe it was
// drawn over (null before there is one). sent by the main thread at the
// end of every frame, for each viewport a device controls. the instance
// builds its cursor rays from this rather than asking for them. UiCover is
// where the player's UI showed that frame (OverlayController::CoverOf): a
// press on it is the UI's, and selects nothing behind it
struct CameraFrameEvent {
  CameraSnapshot Camera;
  const Globe* World;
  std::vector<ScreenRect> UiCover;
  CameraFrameEvent(const CameraSnapshot& Snapshot, const Globe* Drawn,
                   std::vector<ScreenRect> Cover = {})
      : Camera(Snapshot), World(Drawn), UiCover(std::move(Cover)) {}
};
