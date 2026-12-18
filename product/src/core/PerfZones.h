// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>
#include <vector>

// named stretches of code timed in every configuration, Release included
// (Tracy is in Debug only). a zone costs one relaxed load while recording is
// off. tools/drive.py's measure turns it on for a stretch of play and reads
// the totals back, so a feature's share of a frame or a tick is a number.
//
//   void Thing() {
//     PERF_ZONE("sim/Thing");
//     ...
//   }
//
// a name's "/" groups it: the part before the first one is its category.
// times are inclusive of the zones inside, and are summed over every thread
// that ran the zone, so a zone on a pool thread can exceed the frame's time

// one place in the code, made once on first use
class PerfZone {
 public:
  explicit PerfZone(const char* ZoneName);
  PerfZone(const PerfZone&) = delete;
  PerfZone& operator=(const PerfZone&) = delete;

  void Add(int64_t Nanoseconds);

  const char* Name;
  std::atomic<int64_t> TotalNs{0};
  std::atomic<int64_t> Calls{0};
  std::atomic<int64_t> MaxNs{0};
};

// one name's totals since recording began
struct PerfSample {
  std::string Name;
  double TotalMs = 0;
  int64_t Calls = 0;
  double MaxMs = 0;
};

namespace perf {
void SetRecording(bool On);
bool Recording();
// every zone with at least one call, busiest first, and the totals start
// again from nothing
std::vector<PerfSample> TakeSamples();
// the same without starting again
std::vector<PerfSample> PeekSamples();
}  // namespace perf

// times its own life into a zone, if recording was on at its start
class ScopedPerfZone {
 public:
  explicit ScopedPerfZone(PerfZone* Zone)
      : Zone(perf::Recording() ? Zone : nullptr) {
    if (this->Zone != nullptr) Start = std::chrono::steady_clock::now();
  }
  ~ScopedPerfZone() {
    if (Zone != nullptr) {
      Zone->Add(std::chrono::duration_cast<std::chrono::nanoseconds>(
                    std::chrono::steady_clock::now() - Start)
                    .count());
    }
  }
  ScopedPerfZone(const ScopedPerfZone&) = delete;
  ScopedPerfZone& operator=(const ScopedPerfZone&) = delete;

 private:
  PerfZone* Zone;
  std::chrono::steady_clock::time_point Start;
};

#define PERF_ZONE_JOIN2(A, B) A##B
#define PERF_ZONE_JOIN(A, B) PERF_ZONE_JOIN2(A, B)
#define PERF_ZONE(Name)                                       \
  static PerfZone PERF_ZONE_JOIN(PerfZoneAt, __LINE__)(Name); \
  const ScopedPerfZone PERF_ZONE_JOIN(                        \
      PerfScopeAt, __LINE__)(&PERF_ZONE_JOIN(PerfZoneAt, __LINE__))
