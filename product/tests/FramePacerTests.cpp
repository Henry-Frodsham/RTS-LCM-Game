// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <chrono>

#include "engine/core/FramePacer.h"

using std::chrono::milliseconds;
using std::chrono::nanoseconds;

TEST_CASE("FrameWait - no limit never waits") {
  CHECK_EQ(FrameWait(nanoseconds(0), 0), nanoseconds::zero());
  CHECK_EQ(FrameWait(milliseconds(1), -5), nanoseconds::zero());
}

TEST_CASE("FrameWait - waits out what is left of the frame's period") {
  CHECK_EQ(FrameWait(nanoseconds(0), 100), milliseconds(10));
  CHECK_EQ(FrameWait(milliseconds(4), 100), milliseconds(6));
  CHECK_EQ(FrameWait(milliseconds(4), 50), milliseconds(16));
}

TEST_CASE("FrameWait - a frame as long as the period, or longer, is not "
          "waited on") {
  CHECK_EQ(FrameWait(milliseconds(10), 100), nanoseconds::zero());
  CHECK_EQ(FrameWait(milliseconds(500), 100), nanoseconds::zero());
}
