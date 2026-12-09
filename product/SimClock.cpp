// Copyright (c) 2026 Henry Frodsham
#include "SimClock.h"

#include <cmath>

int SimClock::Advance(float FrameSeconds) {
  if (!std::isfinite(FrameSeconds) || FrameSeconds < 0.f) {
    return 0;
  }
  Accumulated += FrameSeconds;

  int Ticks = 0;
  while (Accumulated >= kSimTickSeconds && Ticks < kMaxSimTicksPerFrame) {
    Accumulated -= kSimTickSeconds;
    ++Ticks;
  }

  // a backlog past the cap is dropped, keeping only the part of a tick
  // already under way
  if (Accumulated >= kSimTickSeconds) {
    Accumulated = std::fmod(Accumulated, static_cast<double>(kSimTickSeconds));
  }
  return Ticks;
}

float SimClock::Alpha() const {
  return static_cast<float>(Accumulated / kSimTickSeconds);
}
