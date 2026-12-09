// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <limits>  // NOLINT(build/include_order)

#include "SimClock.h"

// the simulation used to be handed the render frame's length and stepped once
// a frame by it, so how far a unit walked or how much damage landed depended
// on the frame rate. SimClock turns frames into whole fixed ticks instead

TEST_CASE("SimClock - a frame exactly one tick long runs one tick") {
  SimClock Clock;
  CHECK_EQ(Clock.Advance(kSimTickSeconds), 1);
}

TEST_CASE("SimClock - short frames add up until a tick is due") {
  SimClock Clock;
  const float Quarter = kSimTickSeconds / 4.f;
  CHECK_EQ(Clock.Advance(Quarter), 0);
  CHECK_EQ(Clock.Advance(Quarter), 0);
  CHECK_EQ(Clock.Advance(Quarter), 0);
  CHECK_EQ(Clock.Advance(Quarter), 1);
  CHECK_EQ(Clock.Advance(Quarter), 0);
}

TEST_CASE("SimClock - a long frame runs several ticks and keeps the rest") {
  SimClock Clock;
  CHECK_EQ(Clock.Advance(kSimTickSeconds * 2.5f), 2);
  // the half tick left over and three quarters more make one, with a quarter
  // left; another half isn't enough for a second. none of these lands on a
  // tick exactly, so float rounding can't tip a check either way
  CHECK_EQ(Clock.Advance(kSimTickSeconds * 0.75f), 1);
  CHECK_EQ(Clock.Advance(kSimTickSeconds * 0.5f), 0);
}

TEST_CASE("SimClock - a frame past the cap runs the most ticks allowed and "
          "drops the backlog") {
  SimClock Clock;
  CHECK(Clock.Advance(kSimTickSeconds * (kMaxSimTicksPerFrame + 10)) ==
        kMaxSimTicksPerFrame);
  // the ten ticks over the cap are gone, not waiting to burst out next frame
  CHECK_EQ(Clock.Advance(0.f), 0);
  CHECK_EQ(Clock.Advance(kSimTickSeconds), 1);
}

TEST_CASE("SimClock - a negative or non-finite frame adds nothing") {
  SimClock Clock;
  CHECK_EQ(Clock.Advance(-1.f), 0);
  CHECK_EQ(Clock.Advance(std::numeric_limits<float>::quiet_NaN()), 0);
  CHECK_EQ(Clock.Advance(std::numeric_limits<float>::infinity()), 0);
  CHECK_EQ(Clock.Advance(kSimTickSeconds / 2.f), 0);
  CHECK_EQ(Clock.Advance(kSimTickSeconds / 2.f), 1);
}

TEST_CASE("SimClock - the number of ticks doesn't depend on how a second is "
          "cut into frames") {
  SimClock Fast;
  SimClock Slow;
  int FastTicks = 0;
  int SlowTicks = 0;
  // one second at 160 frames a second, and at 10. both cut a tick into
  // powers of two, so neither drifts by rounding
  for (int i = 0; i < 160; ++i) {
    FastTicks += Fast.Advance(kSimTickSeconds / 8.f);
  }
  for (int i = 0; i < 10; ++i) {
    SlowTicks += Slow.Advance(kSimTickSeconds * 2.f);
  }
  CHECK_EQ(FastTicks, 20);
  CHECK_EQ(SlowTicks, 20);
}
