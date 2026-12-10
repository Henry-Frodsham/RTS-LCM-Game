// Copyright (c) 2026 Henry Frodsham
#include "sim/SimClock.h"

#include <algorithm>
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

void SimClock::Refund(int Ticks) {
  if (Ticks <= 0) {
    return;
  }
  Accumulated = std::min(Accumulated + Ticks * double{kSimTickSeconds},
                         kMaxSimTicksPerFrame * double{kSimTickSeconds});
}

float SimClock::Alpha() const {
  return static_cast<float>(std::min(Accumulated / kSimTickSeconds, 1.0));
}
