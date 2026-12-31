// Copyright (c) 2026 Henry Frodsham
#include "engine/core/FrameWatchdog.h"

#include <utility>

FrameWatchdog::FrameWatchdog(std::chrono::milliseconds Limit,
                             std::function<void()> OnStall,
                             std::chrono::milliseconds Poll)
    : Limit(Limit),
      Poll(Poll),
      OnStall(std::move(OnStall)),
      Watcher([this]() { Watch(); }) {}

FrameWatchdog::~FrameWatchdog() {
  Stopping = true;
  Watcher.join();
}

void FrameWatchdog::Watch() {
  using Clock = std::chrono::steady_clock;
  uint64_t Seen = Beats;
  Clock::time_point Since = Clock::now();
  bool Reported = false;
  while (!Stopping) {
    std::this_thread::sleep_for(Poll);
    const uint64_t Now = Beats;
    if (Now != Seen) {
      Seen = Now;
      Since = Clock::now();
      Reported = false;
    } else if (!Reported && Clock::now() - Since >= Limit) {
      Reported = true;
      OnStall();
    }
  }
}
