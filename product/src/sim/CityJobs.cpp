// Copyright (c) 2026 Henry Frodsham
#include "sim/CityJobs.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "sim/SimClock.h"

std::vector<int32_t> JobSlots(const JobsSpec& Spec, const BiomeCounts& Land) {
  const std::size_t Count = Spec.Jobs.size();
  std::vector<int32_t> Slots(Count, 0);
  int64_t Left = std::max(Spec.Slots, int32_t{0});
  for (std::size_t i = 0; i < Count; ++i) {
    Slots[i] = static_cast<int32_t>(
        std::min<int64_t>(std::max(Spec.Jobs[i].Fixed, int32_t{0}), Left));
    Left -= Slots[i];
  }

  // each job's weight over the land, in whole numbers so every simulation
  // shares the same slots out
  std::vector<int64_t> Weight(Count, 0);
  int64_t Total = 0;
  for (std::size_t i = 0; i < Count; ++i) {
    if (Spec.Jobs[i].Fixed > 0) continue;
    for (std::size_t b = 0; b < kBiomeCount; ++b) {
      Weight[i] += int64_t{std::max(Land[b], int32_t{0})} *
                   std::max(Spec.Jobs[i].Weights[b], int32_t{0});
    }
    Total += Weight[i];
  }
  if (Total == 0 || Left == 0) {
    return Slots;
  }
  std::vector<int64_t> Remainder(Count, 0);
  int64_t Given = 0;
  for (std::size_t i = 0; i < Count; ++i) {
    Slots[i] += static_cast<int32_t>(Left * Weight[i] / Total);
    Given += Left * Weight[i] / Total;
    Remainder[i] = Left * Weight[i] % Total;
  }
  for (; Given < Left; ++Given) {
    // the largest remainder still waiting, the earliest job on a tie
    std::size_t Best = 0;
    for (std::size_t i = 1; i < Count; ++i) {
      if (Remainder[i] > Remainder[Best]) Best = i;
    }
    ++Slots[Best];
    Remainder[Best] = -1;
  }
  return Slots;
}

CityJobsComponent StartingJobs(const JobsSpec& Spec, const BiomeCounts& Land) {
  CityJobsComponent City;
  City.Jobs = Spec.Jobs;
  City.Slots = JobSlots(Spec, Land);
  City.Caps = City.Slots;
  City.Filled.assign(City.Jobs.size(), 0);
  return City;
}

void FillJobs(CityJobsComponent* City, const ClassCounts& Heads) {
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    City->Idle[c] = std::max(Heads[c], int32_t{0});
  }
  City->Security = 0;
  for (std::size_t i = 0; i < City->Jobs.size(); ++i) {
    const JobSpec& Job = City->Jobs[i];
    int32_t& Workers = City->Idle[static_cast<std::size_t>(Job.Class)];
    const int32_t Room =
        std::clamp(City->Caps[i], int32_t{0}, std::max(City->Slots[i], 0));
    City->Filled[i] = std::min(Workers, Room);
    Workers -= City->Filled[i];
    City->Security += City->Filled[i] * Job.Security;
  }
}

bool AdjustJobCap(CityJobsComponent* City, const std::string& Job,
                  int32_t Delta) {
  for (std::size_t i = 0; i < City->Jobs.size(); ++i) {
    if (City->Jobs[i].Name != Job) continue;
    const int64_t Moved = int64_t{City->Caps[i]} + Delta;
    City->Caps[i] = static_cast<int32_t>(
        std::clamp<int64_t>(Moved, 0, std::max(City->Slots[i], 0)));
    return true;
  }
  return false;
}

namespace {
using Amounts = std::array<int64_t, kResourceCount>;

// Rate a minute from Workers, never below none
Amounts Times(const ResourceCounts& Rate, int32_t Workers) {
  Amounts Out{};
  for (std::size_t r = 0; r < kResourceCount; ++r) {
    Out[r] = int64_t{Workers} * std::max(Rate[r], int32_t{0});
  }
  return Out;
}

int32_t Saturated(int64_t Value) {
  return static_cast<int32_t>(
      std::clamp<int64_t>(Value, 0, std::numeric_limits<int32_t>::max()));
}
}  // namespace

void WorkJobs(entt::registry* Registry) {
  // a unit is 100 hundredths a minute's worth of ticks
  static const int64_t kWorkPerUnit =
      int64_t{100} * std::lround(60.f / kSimTickSeconds);
  for (auto [Entity, Jobs, People, Stock] :
       Registry
           ->view<CityJobsComponent, CityPopulationComponent,
                  CityStockComponent>()
           .each()) {
    FillJobs(&Jobs, People.Heads);
    // whether the stock holds Wanted on top of what is used up already
    const auto Covers = [&Stock](const Amounts& Wanted) {
      for (std::size_t r = 0; r < kResourceCount; ++r) {
        if (Wanted[r] > 0 && Stock.Used[r] + Wanted[r] >
                                 int64_t{Stock.Stock[r]} * kWorkPerUnit) {
          return false;
        }
      }
      return true;
    };
    const auto Take = [&Stock](const Amounts& Wanted) {
      for (std::size_t r = 0; r < kResourceCount; ++r) {
        Stock.Used[r] += Wanted[r];
      }
    };
    Amounts Supply{};
    Amounts Demand{};
    for (std::size_t i = 0; i < Jobs.Jobs.size(); ++i) {
      if (Jobs.Filled[i] <= 0) continue;
      const JobSpec& Job = Jobs.Jobs[i];
      const Amounts Inputs = Times(Job.Inputs, Jobs.Filled[i]);
      const Amounts Upkeep = Times(Job.Upkeep, Jobs.Filled[i]);
      for (std::size_t r = 0; r < kResourceCount; ++r) {
        Demand[r] += Inputs[r] + Upkeep[r];
      }
      if (!Covers(Inputs)) continue;
      Take(Inputs);
      const Amounts Made = Times(Job.PerMinute, Jobs.Filled[i]);
      for (std::size_t r = 0; r < kResourceCount; ++r) {
        Supply[r] += Made[r];
        Stock.Progress[r] += Made[r];
      }
      if (Covers(Upkeep)) Take(Upkeep);
    }
    for (std::size_t r = 0; r < kResourceCount; ++r) {
      const int64_t Gone = Stock.Used[r] / kWorkPerUnit;
      Stock.Used[r] %= kWorkPerUnit;
      const int64_t Made = Stock.Progress[r] / kWorkPerUnit;
      Stock.Progress[r] %= kWorkPerUnit;
      Stock.Stock[r] = Saturated(int64_t{Stock.Stock[r]} - Gone + Made);
      Stock.Supply[r] = Saturated(Supply[r]);
      Stock.Demand[r] = Saturated(Demand[r]);
      Stock.Prices[r] = MarketPrice(kResources[r].BasePrice, Stock.Supply[r],
                                    Stock.Demand[r], Stock.Stock[r]);
    }
  }
}
