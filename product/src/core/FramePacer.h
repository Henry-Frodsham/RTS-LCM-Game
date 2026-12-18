// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <chrono>

// how much longer a frame that has taken Elapsed must wait to last no less
// than a MaxFps-th of a second. nothing, for no limit (MaxFps 0) or a frame
// that has already taken that long
inline std::chrono::nanoseconds FrameWait(std::chrono::nanoseconds Elapsed,
                                          int MaxFps) {
  if (MaxFps <= 0) return std::chrono::nanoseconds::zero();
  const std::chrono::nanoseconds Period(1'000'000'000LL / MaxFps);
  return Elapsed >= Period ? std::chrono::nanoseconds::zero()
                           : Period - Elapsed;
}
