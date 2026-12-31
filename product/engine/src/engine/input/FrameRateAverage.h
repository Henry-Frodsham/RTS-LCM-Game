// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cmath>

// the frame rate averaged over a stretch of time, so a counter shows a number
// that can be read rather than one that changes every frame
class FrameRateAverage {
 public:
  explicit FrameRateAverage(double WindowSeconds = 0.5)
      : Window(WindowSeconds) {}

  // counts one frame of DeltaTime seconds. true once the frames counted
  // since the last average cover the window, when Fps and FrameMs are new
  bool AddFrame(float DeltaTime) {
    // a stalled or broken clock says nothing about the frame rate
    if (!std::isfinite(DeltaTime) || DeltaTime <= 0.f) {
      return false;
    }
    Elapsed += DeltaTime;
    ++Frames;
    if (Elapsed < Window) {
      return false;
    }
    Average = Frames / Elapsed;
    Elapsed = 0.0;
    Frames = 0;
    return true;
  }

  // 0 until the first window has passed
  double Fps() const { return Average; }
  double FrameMs() const { return Average > 0.0 ? 1000.0 / Average : 0.0; }

 private:
  double Window;
  double Elapsed = 0.0;
  int Frames = 0;
  double Average = 0.0;
};
