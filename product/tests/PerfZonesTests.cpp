// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>
#include <thread>  // NOLINT(build/c++11)
#include <vector>

#include "engine/core/PerfZones.h"

namespace {
int64_t CallsOf(const std::string& Name) {
  for (const PerfSample& Sample : perf::PeekSamples()) {
    if (Sample.Name == Name) return Sample.Calls;
  }
  return 0;
}

void Visit() { PERF_ZONE("test/visit"); }
}  // namespace

TEST_CASE("PerfZones - nothing is counted until recording is on") {
  perf::SetRecording(false);
  perf::TakeSamples();
  Visit();
  CHECK_EQ(CallsOf("test/visit"), 0);
  perf::SetRecording(true);
  Visit();
  Visit();
  perf::SetRecording(false);
  CHECK_EQ(CallsOf("test/visit"), 2);
}

TEST_CASE("PerfZones - taking samples starts the totals again") {
  perf::SetRecording(true);
  Visit();
  const std::vector<PerfSample> Taken = perf::TakeSamples();
  perf::SetRecording(false);
  bool Found = false;
  for (const PerfSample& Sample : Taken) Found |= Sample.Name == "test/visit";
  CHECK(Found);
  CHECK_EQ(CallsOf("test/visit"), 0);
}

TEST_CASE("PerfZones - threads add to one zone without losing a call") {
  perf::SetRecording(true);
  perf::TakeSamples();
  std::vector<std::thread> Threads;
  for (int Each = 0; Each < 4; ++Each) {
    Threads.emplace_back([]() {
      for (int Call = 0; Call < 250; ++Call) Visit();
    });
  }
  for (std::thread& Thread : Threads) Thread.join();
  perf::SetRecording(false);
  CHECK_EQ(CallsOf("test/visit"), 1000);
}

TEST_CASE("PerfZones - two sites with a name are one zone to a reader") {
  perf::SetRecording(true);
  perf::TakeSamples();
  {
    PERF_ZONE("test/shared");
  }
  {
    PERF_ZONE("test/shared");
  }
  perf::SetRecording(false);
  CHECK_EQ(CallsOf("test/shared"), 2);
}
