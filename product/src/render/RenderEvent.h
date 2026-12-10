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
#include "core/SimMath.h"
#include "sim/UnitRenderEvent.h"

// only used here as a pointer type - previously relied on whichever
// translation unit happened to #include "render/ViewPortController.h" before
// this file (e.g. via OverlayEvent.h), which broke as soon as a header pulling
// in RenderEvent.h first was added ahead of that in RenderSystem.h
class ViewPortController;

// common events issued to render system
// self explanatory
// e.g ScaleEntityEvent - Scales an entity
//
// the events the simulation sends - a unit's render objects, its position,
// the health bar snapshot, the path preview - are in UnitRenderEvent.h, which
// carries the simulation's own math and no Ogre types. this file is for the
// events only the render side and the UI send

struct ScaleEntityEvent {
  std::string EntName;
  float NewScale;
  ScaleEntityEvent(std::string EntN, float NewS)
      : EntName(EntN), NewScale(NewS) {}
};

struct ChangeCameraOrbitAngleEvent {
  ViewPortController* ViewportToControl;
  Vec2 RelativeMotion;
  ChangeCameraOrbitAngleEvent(Vec2 RelMotion, ViewPortController* VPC)
      : RelativeMotion(RelMotion), ViewportToControl(VPC) {}
};

struct ChangeCameraOrbitDepthEvent {
  ViewPortController* ViewportToControl;
  float WheelDelta;
  ChangeCameraOrbitDepthEvent(float WheelY, ViewPortController* VPC)
      : WheelDelta(WheelY), ViewportToControl(VPC) {}
};
