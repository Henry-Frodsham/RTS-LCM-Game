// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <limits>  // NOLINT(build/include_order)

#include "sim/SimClock.h"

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

TEST_CASE("SimClock - refunded ticks are due again on the next frame") {
  SimClock Clock;
  REQUIRE_EQ(Clock.Advance(kSimTickSeconds * 3), 3);
  Clock.Refund(2);
  CHECK_EQ(Clock.Advance(0.f), 2);
  CHECK_EQ(Clock.Advance(0.f), 0);
}

TEST_CASE("SimClock - the refunded backlog is capped like Advance's") {
  SimClock Clock;
  Clock.Refund(100);
  CHECK_EQ(Clock.Advance(0.f), kMaxSimTicksPerFrame);
  CHECK_EQ(Clock.Advance(0.f), 0);
}

TEST_CASE("SimClock - refunding nothing or less changes nothing") {
  SimClock Clock;
  Clock.Advance(kSimTickSeconds * 0.5f);
  const float Before = Clock.Alpha();
  Clock.Refund(0);
  Clock.Refund(-3);
  CHECK_EQ(Clock.Alpha(), Before);
  CHECK_EQ(Clock.Advance(0.f), 0);
}

TEST_CASE("SimClock - while ticks are owed, units are drawn at the last "
          "tick") {
  SimClock Clock;
  Clock.Refund(2);
  CHECK_EQ(Clock.Alpha(), 1.f);
}

// RunTicks, timed by a fake clock that moves on by Cost every tick
namespace {
struct FakeTicks {
  double Clock = 100.0;
  double Cost = 0.0;
  int Steps = 0;
  int RefuseFrom = -1;  // the step that first returns false, or -1 for none

  int Run(int Ticks) {
    return RunTicks(
        Ticks,
        [this]() {
          if (Steps == RefuseFrom) {
            return false;
          }
          ++Steps;
          Clock += Cost;
          return true;
        },
        [this]() { return Clock; });
  }
};
}  // namespace

TEST_CASE("RunTicks - ticks quicker than real time all run") {
  FakeTicks Fake;
  Fake.Cost = kSimTickSeconds / 10.0;
  CHECK_EQ(Fake.Run(kMaxSimTicksPerFrame), kMaxSimTicksPerFrame);
  CHECK_EQ(Fake.Steps, kMaxSimTicksPerFrame);
}

TEST_CASE("RunTicks - a tick slower than real time is the batch's last") {
  FakeTicks Fake;
  Fake.Cost = kSimTickSeconds * 1.5;
  CHECK_EQ(Fake.Run(kMaxSimTicksPerFrame), 1);
  CHECK_EQ(Fake.Steps, 1);
}

TEST_CASE("RunTicks - stops once the batch as a whole has run past a tick") {
  FakeTicks Fake;
  // three of these take 0.6 of a tick, the fourth takes it past
  Fake.Cost = kSimTickSeconds * 0.3;
  CHECK_EQ(Fake.Run(kMaxSimTicksPerFrame), 4);
}

TEST_CASE("RunTicks - a step that can't run ends the batch without counting") {
  FakeTicks Fake;
  Fake.RefuseFrom = 2;
  CHECK_EQ(Fake.Run(kMaxSimTicksPerFrame), 2);
  Fake.Steps = 0;
  Fake.RefuseFrom = 0;
  CHECK_EQ(Fake.Run(kMaxSimTicksPerFrame), 0);
}

TEST_CASE("RunTicks - no ticks asked for runs none") {
  FakeTicks Fake;
  CHECK_EQ(Fake.Run(0), 0);
  CHECK_EQ(Fake.Run(-3), 0);
  CHECK_EQ(Fake.Steps, 0);
}

TEST_CASE("SimClock - time that passes while ticks run is kept, up to the "
          "cap") {
  // what the main loop does while the last ticks are still running: the
  // ticks Advance makes due are given straight back, to run once those finish
  SimClock Clock;
  Clock.Refund(Clock.Advance(kSimTickSeconds * 1.5f));
  Clock.Refund(Clock.Advance(kSimTickSeconds));
  CHECK_EQ(Clock.Advance(0.f), 2);
  Clock.Refund(Clock.Advance(kSimTickSeconds * (kMaxSimTicksPerFrame + 3)));
  CHECK_EQ(Clock.Advance(0.f), kMaxSimTicksPerFrame);
}
