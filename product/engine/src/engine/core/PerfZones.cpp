// Copyright (c) 2026 Henry Frodsham
#include "engine/core/PerfZones.h"

#include <algorithm>
#include <map>
#include <mutex>  // NOLINT(build/c++11)
#include <string>
#include <utility>
#include <vector>

namespace {
std::atomic<bool> RecordingOn{false};

struct Registry {
  std::mutex Lock;
  std::vector<PerfZone*> Zones;
};

// made on first use, and never destroyed: zones are statics in functions that
// may still run as the program ends
Registry& Zones() {
  static Registry* Instance = new Registry();
  return *Instance;
}

std::vector<PerfSample> Collect(bool Reset) {
  // two places in the code may share a name: they are one zone to a reader
  std::map<std::string, PerfSample> ByName;
  {
    Registry& All = Zones();
    const std::lock_guard<std::mutex> Guard(All.Lock);
    for (PerfZone* Zone : All.Zones) {
      const int64_t Calls =
          Reset ? Zone->Calls.exchange(0) : Zone->Calls.load();
      const int64_t Total =
          Reset ? Zone->TotalNs.exchange(0) : Zone->TotalNs.load();
      const int64_t Max = Reset ? Zone->MaxNs.exchange(0) : Zone->MaxNs.load();
      if (Calls == 0) continue;
      PerfSample& Sample = ByName[Zone->Name];
      Sample.Name = Zone->Name;
      Sample.Calls += Calls;
      Sample.TotalMs += static_cast<double>(Total) / 1e6;
      Sample.MaxMs = std::max(Sample.MaxMs, static_cast<double>(Max) / 1e6);
    }
  }
  std::vector<PerfSample> Result;
  Result.reserve(ByName.size());
  for (auto& [Name, Sample] : ByName) Result.push_back(std::move(Sample));
  std::sort(Result.begin(), Result.end(),
            [](const PerfSample& A, const PerfSample& B) {
              return A.TotalMs != B.TotalMs ? A.TotalMs > B.TotalMs
                                            : A.Name < B.Name;
            });
  return Result;
}
}  // namespace

PerfZone::PerfZone(const char* ZoneName) : Name(ZoneName) {
  Registry& All = Zones();
  const std::lock_guard<std::mutex> Guard(All.Lock);
  All.Zones.push_back(this);
}

void PerfZone::Add(int64_t Nanoseconds) {
  TotalNs.fetch_add(Nanoseconds, std::memory_order_relaxed);
  Calls.fetch_add(1, std::memory_order_relaxed);
  int64_t Seen = MaxNs.load(std::memory_order_relaxed);
  while (Nanoseconds > Seen &&
         !MaxNs.compare_exchange_weak(Seen, Nanoseconds,
                                      std::memory_order_relaxed)) {
  }
}

namespace perf {
void SetRecording(bool On) { RecordingOn.store(On, std::memory_order_relaxed); }
bool Recording() { return RecordingOn.load(std::memory_order_relaxed); }
std::vector<PerfSample> TakeSamples() { return Collect(true); }
std::vector<PerfSample> PeekSamples() { return Collect(false); }
}  // namespace perf
