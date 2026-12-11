// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <utility>
#include <vector>

#include "sim/CityPopulation.h"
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
// City), by class. sent by the world thread at the end of a tick when they
// differ from the last the player was sent
struct CityPopulationEvent {
  ClassCounts Heads;
  explicit CityPopulationEvent(const ClassCounts& Counts) : Heads(Counts) {}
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
