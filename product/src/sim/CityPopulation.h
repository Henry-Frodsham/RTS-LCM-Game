// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <vector>

#include <entt/entt.hpp>

#include "sim/CityResources.h"
#include "sim/SimClock.h"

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

// one need: Amount hundredths a head a minute of any one of Goods (indexes
// into its city's goods), which substitute for each other
struct NeedSpec {
  std::vector<int32_t> Goods;
  int32_t Amount = 0;
  bool operator==(const NeedSpec&) const = default;
};

// a class's needs in strata, each bought only once the one before is met:
// basics first, then comforts, then luxuries
enum class Stratum : uint8_t { Basic, Comfort, Luxury, Count };
inline constexpr std::size_t kStrataCount =
    static_cast<std::size_t>(Stratum::Count);
// each stratum's key in resources/entities/blueprints.json
inline constexpr std::array<const char*, kStrataCount> kStratumKeys = {
    "basic", "comfort", "luxury"};
using Strata = std::array<std::vector<NeedSpec>, kStrataCount>;
using ClassNeeds = std::array<Strata, kSocialClassCount>;

// a share of the whole, worked in integers so every simulation agrees
inline constexpr int32_t kWholeShare = 10000;
// every class's needs wholly met
constexpr ClassCounts AllMet() {
  ClassCounts Met{};
  for (int32_t& Share : Met) Share = kWholeShare;
  return Met;
}
// no class short of any good
constexpr ClassCounts NoneLacking() {
  ClassCounts Lacking{};
  for (int32_t& Good : Lacking) Good = kNoGood;
  return Lacking;
}

// no limit on a city's people
inline constexpr int32_t kNoCapacity = std::numeric_limits<int32_t>::max();

// a city's population as its blueprint starts it: Start heads, split by Mix
// (percentages of it, which a blueprint has add up to 100), and one more
// head every SecondsPerPerson until there are Capacity. a city with Start 0
// has no one, and never grows. Needs is what one head of each class buys a
// minute, by stratum. Wages is what an employed head of each class is paid
// a minute to begin with, in hundredths of money, Taxes the percent of its
// pay its city's owner takes, Savings the whole coins each head of a
// class starts with, and Invests the percent of its savings it puts into
// its city's investment pool a minute (InvestSavings)
struct PopulationSpec {
  int32_t Start = 0;
  ClassCounts Mix{};
  float SecondsPerPerson = 0.f;
  int32_t Capacity = kNoCapacity;
  ClassNeeds Needs{};
  ClassCounts Wages{};
  ClassCounts Taxes{};
  ClassCounts Savings{};
  ClassCounts Invests{};
};

// money worked towards in a minute's ticks: a whole coin is
// kMoneyPerCoin of it, so a rate in hundredths of money a minute adds up
// to whole coins over a minute's ticks without rounding
inline constexpr int64_t kMoneyPerCoin =
    int64_t{100} * static_cast<int64_t>(60.f / kSimTickSeconds + 0.5f);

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
  // as PopulationSpec has them, and as of the last turn of work
  // (WorkBuildings), out of kWholeShare: the share of each class's basic
  // needs met, which sets how fast the city grows, and its standard of
  // living, the share of each stratum it bought added up, so up to
  // kStrataCount wholes
  ClassNeeds Needs{};
  ClassCounts Met = AllMet();
  ClassCounts Living{};
  // the basic good each class is shortest of, as of the same turn, for want
  // of money or of stock, or kNoGood
  ClassCounts Lacking = NoneLacking();
  ClassCounts Taxes{};
  ClassCounts Invests{};
  // what an employed head of each class is paid a minute, in hundredths of
  // money (CityBuildings.h), and what each class has saved, in
  // kMoneyPerCoin a coin
  ClassCounts Wages{};
  std::array<int64_t, kSocialClassCount> Savings{};
  // what a head of each class took home a minute, its pay less taxes, as
  // of the last turn of work, in hundredths of money
  ClassCounts Income{};
  // ticks until wages next drift (DriftWages)
  int32_t TicksToDrift = 0;
  // growth earned towards the next tick of countdown to a new head: a
  // city grows at the share of its needs met (MetOverall)
  int32_t GrowthCredit = 0;

  int32_t Total() const;
  // the share of every head's needs met, weighing each class by its heads.
  // all of it with no one
  int32_t MetOverall() const;
  // the class furthest below its share with one more head, the first in
  // SocialClass order on a tie, and one more head in it
  std::size_t NextClass() const;
  void AddPerson();
};

// Spec's starting population: each class's share rounded down, then the
// heads that rounding lost added one at a time as AddPerson adds them. no
// more than its capacity, which is never below 0, each class with its starting
// savings
CityPopulationComponent StartingPopulation(const PopulationSpec& Spec);

// one tick of growth for every city with room for more, as fast as its
// needs are met: none with none of them met. a city with buildings waits
// while the class its next head would join has no room to grow in them
// (RoomToGrow)
void GrowCities(entt::registry* Registry);
