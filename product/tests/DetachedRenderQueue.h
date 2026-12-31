// Copyright (c) 2026 Henry Frodsham
#pragma once
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "sim/SimulationLinks.h"

// a render queue nobody reads and no globe, for testing the simulation with
// no renderer behind it. what the simulation sends to the render side piles
// up here and is dropped with the test
struct DetachedRenderQueue {
  EventBus Bus;
  EventQueue Queue{&Bus};

  SimulationLinks Links() { return {&Queue, nullptr}; }
};
