// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "sim/CityHousing.h"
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
// City), by class, and the most its housing holds. sent by the world thread
// at the end of a tick when they differ from the last the player was sent
struct CityPopulationEvent {
  ClassCounts Heads;
  int32_t Capacity;
  explicit CityPopulationEvent(const ClassCounts& Counts,
                               int32_t Most = kNoCapacity)
      : Heads(Counts), Capacity(Most) {}
  bool operator==(const CityPopulationEvent&) const = default;
};

// the same city's market: its stock, supply, demand and price of each
// resource, sent as its people are
struct CityResourcesEvent {
  MarketReport Market;
  explicit CityResourcesEvent(const MarketReport& Report) : Market(Report) {}
  bool operator==(const CityResourcesEvent&) const = default;
};

// the same city's jobs, each by its name (what AdjustJobCapCommand names)
// and label, with its slots, its soft cap and how many are filled, each
// class's heads with no job, and the security its workers keep. sent as its
// people are
struct JobReport {
  std::string Name;
  std::string Label;
  int32_t Slots;
  int32_t Cap;
  int32_t Filled;
  bool operator==(const JobReport&) const = default;
};
struct CityJobsEvent {
  std::vector<JobReport> Jobs;
  ClassCounts Idle;
  int32_t Security;
  CityJobsEvent(std::vector<JobReport> Reports, const ClassCounts& Jobless,
                int32_t Kept)
      : Jobs(std::move(Reports)), Idle(Jobless), Security(Kept) {}
  bool operator==(const CityJobsEvent&) const = default;
};

// what the same city can build, and how far it is with the project under
// way: Active indexes Projects, or is -1 for none, and Percent is 0 to 100.
// sent as its people are
struct CityProjectsEvent {
  std::vector<CityProjectSpec> Projects;
  int32_t Active;
  int32_t Percent;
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
