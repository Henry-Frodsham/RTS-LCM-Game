// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <OGRE/Ogre.h>

#include <entt/entt.hpp>
#include <functional>  // NOLINT(build/include_order)
#include <utility>     // NOLINT(build/include_order)
#include <vector>      // NOLINT(build/include_order)

#include "Biome.h"
#include "EventQueue.h"
#include "InputDevice.h"

// everything a box select found, in no particular order. the render side
// still answers the box (until step 4 commit 4 of
// documents/SoftRestartPlan.md); a click is picked by the simulation (see
// SelectAtCursorCommand)
struct BoxPickResult {
  std::vector<entt::entity> Entities;

  // carried straight through from the gesture that asked. the pick itself has
  // no opinion on what should happen to the current selection, it only has to
  // make sure the answer still knows which gesture it belongs to by the time
  // it crosses back over the queue
  bool Additive{false};

  bool IsEmpty() const { return Entities.empty(); }
};

// start a box select, originating in player general control to render system.
// the rectangle is in the same normalised 0-1 viewport space as a cursor
// position, and may be given corners in any order
struct StartBoxSelectEvent {
  std::vector<float> Origin;
  std::vector<float> Corner;
  InputDevice* Device;
  bool Additive;
  std::function<void(EventQueue*, BoxPickResult)> Callback;
  EventQueue* CallQueue;

  StartBoxSelectEvent(std::vector<float> Start, std::vector<float> End,
                      InputDevice* Dev, bool Add,
                      std::function<void(EventQueue*, BoxPickResult)> Cb,
                      EventQueue* Cq)
      : Origin(Start),
        Corner(End),
        Device(Dev),
        Additive(Add),
        Callback(Cb),
        CallQueue(Cq) {}
};
