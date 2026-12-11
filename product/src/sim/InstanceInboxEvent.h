// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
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

// the stock of each resource in the same city, sent as its people are
struct CityResourcesEvent {
  ResourceCounts Stock;
  explicit CityResourcesEvent(const ResourceCounts& Counts) : Stock(Counts) {}
  bool operator==(const CityResourcesEvent&) const = default;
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
