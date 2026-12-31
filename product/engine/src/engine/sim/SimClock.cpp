// Copyright (c) 2026 Henry Frodsham
#include "engine/sim/SimClock.h"

#include <algorithm>
#include <chrono>
#include <cmath>

int SimClock::Advance(float FrameSeconds) {
  if (!std::isfinite(FrameSeconds) || FrameSeconds < 0.f) {
    return 0;
  }
  Accumulated += FrameSeconds;

  int Ticks = 0;
  while (Accumulated >= TickSeconds && Ticks < kMaxSimTicksPerFrame) {
    Accumulated -= TickSeconds;
    ++Ticks;
  }

  // a backlog past the cap is dropped, keeping only the part of a tick
  // already under way
  if (Accumulated >= TickSeconds) {
    Accumulated = std::fmod(Accumulated, static_cast<double>(TickSeconds));
  }
  return Ticks;
}

void SimClock::Refund(int Ticks) {
  if (Ticks <= 0) {
    return;
  }
  Accumulated = std::min(Accumulated + Ticks * double{TickSeconds},
                         kMaxSimTicksPerFrame * double{TickSeconds});
}

float SimClock::Alpha() const {
  return static_cast<float>(std::min(Accumulated / TickSeconds, 1.0));
}

double SteadySeconds() {
  return std::chrono::duration<double>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

int RunTicks(int Ticks, float TickSeconds, const std::function<bool()>& Step,
             const std::function<double()>& Now) {
  const double Start = Now();
  int Ran = 0;
  while (Ran < Ticks && Step()) {
    ++Ran;
    if (Now() - Start > TickSeconds) {
      break;
    }
  }
  return Ran;
}
