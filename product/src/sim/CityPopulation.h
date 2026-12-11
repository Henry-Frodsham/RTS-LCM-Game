// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>

#include <entt/entt.hpp>

// who lives in a city, by social class. counted in whole heads, never as
// fractions, so every lockstep simulation agrees on them (StateHash.cpp)
enum class SocialClass : uint8_t {
  Unskilled,
  Skilled,
  Noble,
  Wealthy,
  Garrison,  // also hunts
  Count
};

inline constexpr std::size_t kSocialClassCount =
    static_cast<std::size_t>(SocialClass::Count);

// each class's key in resources/entities/blueprints.json and its label on
// the city management tab, in SocialClass order
struct SocialClassName {
  const char* Key;
  const char* Label;
};
inline constexpr std::array<SocialClassName, kSocialClassCount>
    kSocialClassNames = {{
        {"unskilled", "Unskilled"},
        {"skilled", "Skilled"},
        {"noble", "Nobles"},
        {"wealthy", "Wealthy"},
        {"garrison", "Garrison"},
    }};

using ClassCounts = std::array<int32_t, kSocialClassCount>;

// no limit on a city's people
inline constexpr int32_t kNoCapacity = std::numeric_limits<int32_t>::max();

// a city's population as its blueprint starts it: Start heads, split by Mix
// (percentages of it, which a blueprint has add up to 100), and one more
// head every SecondsPerPerson until there are Capacity. a city with Start 0
// has no one, and never grows
struct PopulationSpec {
  int32_t Start = 0;
  ClassCounts Mix{};
  float SecondsPerPerson = 0.f;
  int32_t Capacity = kNoCapacity;
};

struct CityPopulationComponent {
  ClassCounts Heads{};
  // the share of the city each class grows towards, in percent. the
  // blueprint's mix to begin with; free to drift city by city later
  ClassCounts Mix{};
  // ticks between one new head and the next, and until the next. 0 between
  // means it never grows
  int32_t TicksPerPerson = 0;
  int32_t TicksToNextPerson = 0;
  // the most heads its housing holds. it stops growing there
  int32_t Capacity = kNoCapacity;

  int32_t Total() const;
  // one more head, in whichever class is furthest below its share. a tie
  // goes to the class first in SocialClass order
  void AddPerson();
};

// Spec's starting population: each class's share rounded down, then the
// heads that rounding lost added one at a time as AddPerson adds them. no
// more than its capacity, which is never below 0
CityPopulationComponent StartingPopulation(const PopulationSpec& Spec);

// one tick of growth for every city with room for more
void GrowCities(entt::registry* Registry);
