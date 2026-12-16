// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <atomic>
#include <chrono>      // NOLINT(build/c++11)
#include <functional>  // NOLINT(build/include_order)
#include <thread>      // NOLINT(build/c++11)

// notices when the main loop stops: its thread calls Beat once a frame, and
// if a Limit goes by with none, OnStall runs on the watchdog's own thread,
// once for each stall. the stability sweep (--fuzz) breaks into its debugger
// there, which shows every thread's stack where the hang is
class FrameWatchdog {
 public:
  FrameWatchdog(
      std::chrono::milliseconds Limit, std::function<void()> OnStall,
      std::chrono::milliseconds Poll = std::chrono::milliseconds(250));
  ~FrameWatchdog();
  FrameWatchdog(const FrameWatchdog&) = delete;
  FrameWatchdog& operator=(const FrameWatchdog&) = delete;

  void Beat() { ++Beats; }

 private:
  void Watch();

  std::chrono::milliseconds Limit;
  std::chrono::milliseconds Poll;
  std::function<void()> OnStall;
  std::atomic<uint64_t> Beats{0};
  std::atomic<bool> Stopping{false};
  std::thread Watcher;
};
