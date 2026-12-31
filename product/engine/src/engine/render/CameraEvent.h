// Copyright (c) 2026 Henry Frodsham
#pragma once
#include "engine/core/SimMath.h"

class ViewPortController;

// turns and zooms a viewport's camera, sent to the render system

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
