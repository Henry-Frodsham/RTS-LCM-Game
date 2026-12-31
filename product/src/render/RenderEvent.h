// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <functional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include <unordered_set>
#include <entt/entt.hpp>

#include "sim/CommonGameObjectComponents.h"
#include "engine/core/SimMath.h"
#include "sim/UnitRenderEvent.h"

// common events issued to render system
// self explanatory
// e.g ScaleEntityEvent - Scales an entity
//
// the events the simulation sends - a unit's render objects, its position,
// the health bar snapshot, the path preview - are in UnitRenderEvent.h, which
// carries the simulation's own math and no Ogre types. this file is for the
// events only the render side and the UI send. the camera's are in
// CameraEvent.h

struct ScaleEntityEvent {
  std::string EntName;
  float NewScale;
  ScaleEntityEvent(std::string EntN, float NewS)
      : EntName(EntN), NewScale(NewS) {}
};
