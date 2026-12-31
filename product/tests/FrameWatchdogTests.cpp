// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <atomic>
#include <chrono>  // NOLINT(build/c++11)
#include <thread>  // NOLINT(build/c++11)

#include "engine/core/FrameWatchdog.h"

using std::chrono::milliseconds;

// waits up to a few seconds for Done, so a slow machine fails nothing: the
// outcome doesn't depend on when the watchdog's thread is scheduled
namespace {
template <typename Done>
bool Eventually(Done Check) {
  for (int Waited = 0; Waited < 500 && !Check(); ++Waited) {
    std::this_thread::sleep_for(milliseconds(10));
  }
  return Check();
}
}  // namespace

TEST_CASE("FrameWatchdog - a stalled loop is reported once") {
  std::atomic<int> Stalls{0};
  FrameWatchdog Dog(milliseconds(30), [&Stalls]() { ++Stalls; },
                    milliseconds(5));
  CHECK(Eventually([&Stalls]() { return Stalls.load() == 1; }));
  std::this_thread::sleep_for(milliseconds(100));
  CHECK_EQ(Stalls.load(), 1);
}

TEST_CASE("FrameWatchdog - a loop that keeps beating is never reported") {
  std::atomic<int> Stalls{0};
  FrameWatchdog Dog(milliseconds(2000), [&Stalls]() { ++Stalls; },
                    milliseconds(5));
  for (int Frame = 0; Frame < 50; ++Frame) {
    Dog.Beat();
    std::this_thread::sleep_for(milliseconds(2));
  }
  CHECK_EQ(Stalls.load(), 0);
}

TEST_CASE("FrameWatchdog - destroying it stops its thread at once") {
  const auto Start = std::chrono::steady_clock::now();
  {
    FrameWatchdog Dog(milliseconds(60000), []() {}, milliseconds(5));
  }
  CHECK_LT(std::chrono::steady_clock::now() - Start, std::chrono::seconds(5));
}
