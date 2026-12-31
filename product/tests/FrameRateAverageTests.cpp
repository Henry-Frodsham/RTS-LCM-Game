// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <limits>

#include "engine/input/FrameRateAverage.h"

// the frame times are powers of two, so every sum is exact

TEST_CASE("FrameRateAverage - nothing is reported before the window passes") {
  FrameRateAverage Average(0.5);
  CHECK_FALSE(Average.AddFrame(0.125f));
  CHECK_FALSE(Average.AddFrame(0.125f));
  CHECK_FALSE(Average.AddFrame(0.125f));
  CHECK_EQ(Average.Fps(), 0.0);
  CHECK_EQ(Average.FrameMs(), 0.0);
}

TEST_CASE("FrameRateAverage - steady frames average to their own rate") {
  FrameRateAverage Average(0.5);
  for (int i = 0; i < 3; ++i) {
    Average.AddFrame(0.125f);
  }
  CHECK(Average.AddFrame(0.125f));
  CHECK_EQ(Average.Fps(), 8.0);
  CHECK_EQ(Average.FrameMs(), 125.0);
}

TEST_CASE("FrameRateAverage - uneven frames average over the time they "
          "took") {
  FrameRateAverage Average(0.5);
  Average.AddFrame(0.25f);
  Average.AddFrame(0.125f);
  CHECK(Average.AddFrame(0.125f));
  CHECK_EQ(Average.Fps(), 6.0);
}

TEST_CASE("FrameRateAverage - each window starts afresh") {
  FrameRateAverage Average(0.5);
  CHECK(Average.AddFrame(0.5f));
  CHECK_EQ(Average.Fps(), 2.0);

  CHECK_FALSE(Average.AddFrame(0.25f));
  // the last average is kept until the next window is done
  CHECK_EQ(Average.Fps(), 2.0);
  CHECK(Average.AddFrame(0.25f));
  CHECK_EQ(Average.Fps(), 4.0);
}

TEST_CASE("FrameRateAverage - a frame longer than the window is reported "
          "alone") {
  FrameRateAverage Average(0.5);
  CHECK(Average.AddFrame(2.f));
  CHECK_EQ(Average.Fps(), 0.5);
  CHECK_EQ(Average.FrameMs(), 2000.0);
}

TEST_CASE("FrameRateAverage - zero, negative and non-finite frame times are "
          "ignored") {
  FrameRateAverage Average(0.5);
  CHECK_FALSE(Average.AddFrame(0.f));
  CHECK_FALSE(Average.AddFrame(-0.25f));
  CHECK_FALSE(Average.AddFrame(std::numeric_limits<float>::quiet_NaN()));
  CHECK_FALSE(Average.AddFrame(std::numeric_limits<float>::infinity()));
  // none of them was counted as a frame
  CHECK(Average.AddFrame(0.5f));
  CHECK_EQ(Average.Fps(), 2.0);
}
