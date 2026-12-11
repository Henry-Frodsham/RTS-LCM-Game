// Copyright (c) 2026 Henry Frodsham
#include "sim/CityPopulation.h"

#include <algorithm>
#include <cmath>
#include <numeric>

#include "sim/SimClock.h"

int32_t CityPopulationComponent::Total() const {
  return std::accumulate(Heads.begin(), Heads.end(), int32_t{0});
}

void CityPopulationComponent::AddPerson() {
  // how far each class would be below its share with one more head, in
  // hundredths of a head: integers, so every simulation picks alike
  const int64_t After = static_cast<int64_t>(Total()) + 1;
  std::size_t Pick = 0;
  int64_t Widest = INT64_MIN;
  for (std::size_t i = 0; i < kSocialClassCount; ++i) {
    const int64_t Short = Mix[i] * After - int64_t{Heads[i]} * 100;
    if (Short > Widest) {
      Widest = Short;
      Pick = i;
    }
  }
  ++Heads[Pick];
}

CityPopulationComponent StartingPopulation(const PopulationSpec& Spec) {
  CityPopulationComponent Population;
  Population.Capacity = std::max(Spec.Capacity, int32_t{0});
  const int32_t Start =
      std::min(std::max(Spec.Start, int32_t{0}), Population.Capacity);
  for (std::size_t i = 0; i < kSocialClassCount; ++i) {
    Population.Mix[i] = std::max(Spec.Mix[i], int32_t{0});
    Population.Heads[i] = static_cast<int32_t>(
        int64_t{Start} * Population.Mix[i] / 100);
  }
  while (Population.Total() < Start) {
    Population.AddPerson();
  }
  if (Start > 0 && Spec.SecondsPerPerson > 0.f) {
    Population.TicksPerPerson = static_cast<int32_t>(std::max(
        1L, std::lround(Spec.SecondsPerPerson / kSimTickSeconds)));
    Population.TicksToNextPerson = Population.TicksPerPerson;
  }
  return Population;
}

void GrowCities(entt::registry* Registry) {
  for (auto [Entity, City] : Registry->view<CityPopulationComponent>().each()) {
    // a full city's clock stops, so with room again it gains its next head
    // a whole interval later
    if (City.TicksPerPerson <= 0 || City.Total() >= City.Capacity ||
        --City.TicksToNextPerson > 0) {
      continue;
    }
    City.AddPerson();
    City.TicksToNextPerson = City.TicksPerPerson;
  }
}
