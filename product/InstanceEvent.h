// Copyright (c) 2025 Henry Frodsham
#pragma once

#include "GameInstance.h"
#include "InputDevice.h"
#include "SimMath.h"

// for events such as an instance needing to control a viewport or another non
// thread safe request
struct UpstreamOrbitViewport2DEvent {
  Vec2 RelativeMotion;
  GameInstance* InstanceRequesting;

  UpstreamOrbitViewport2DEvent(Vec2 RM, GameInstance* IR)
      : RelativeMotion(RM), InstanceRequesting(IR) {}
};

struct ChangeOrbitDepthEvent {
  float WheelDelta;
  GameInstance* InstanceRequesting;
  ChangeOrbitDepthEvent(float WheelY, GameInstance* Instance)
      : WheelDelta(WheelY), InstanceRequesting(Instance) {}
};
