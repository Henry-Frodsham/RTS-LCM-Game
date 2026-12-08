// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <functional>

#include "EventQueue.h"
#include "Globe.h"

// everything the simulation (WorldManager, ECSHelper) is given to reach
// outside itself. it is handed these rather than reaching for the
// RenderSystem singleton, so it depends on no renderer and can be built in a
// test with a queue nobody reads and no globe at all.
struct SimulationLinks {
  // where render events (UnitRenderEvent.h) go. must not be null: a test that
  // has no renderer passes a queue of its own and never dispatches it
  EventQueue* RenderQueue = nullptr;

  // the built globe, or nullptr before there is one. a function rather than a
  // pointer because the globe is built on a worker after the simulation
  // exists, and only published once complete (see GlobeInterface)
  std::function<const Globe*()> GlobeSource;

  const Globe* CurrentGlobe() const {
    return GlobeSource ? GlobeSource() : nullptr;
  }
};
