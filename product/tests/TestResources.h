// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

#include "sim/CityPopulation.h"
#include "sim/CityResources.h"

// goods written out here rather than read from resources/entities, so a
// change to the game's goods can't change what these tests mean. the same
// goods, in the same order, as the game had when they were written
inline constexpr std::size_t kWood = 0;
inline constexpr std::size_t kStone = 1;
inline constexpr std::size_t kIron = 2;
inline constexpr std::size_t kMeat = 3;
inline constexpr std::size_t kBones = 4;
inline constexpr std::size_t kFur = 5;
inline constexpr std::size_t kTools = 6;
inline constexpr std::size_t kWeapons = 7;
inline constexpr std::size_t kArmour = 8;

inline std::vector<ResourceSpec> TestGoods() {
  return {{"wood", "Wood", 10},     {"stone", "Stone", 10},
          {"iron", "Iron", 25},     {"meat", "Meat", 15},
          {"bones", "Bones", 5},    {"fur", "Fur", 20},
          {"tools", "Tools", 60},   {"weapons", "Weapons", 100},
          {"armour", "Armour", 120}};
}

// TestGoods as a catalogue's "resources" entry, with a comma after it
inline std::string TestGoodsJson() {
  std::string Json = R"("resources": [ )";
  for (const ResourceSpec& Good : TestGoods()) {
    if (Json.back() == '}') Json += ", ";
    Json += R"({ "key": ")" + Good.Key + R"(", "label": ")" + Good.Label +
            R"(", "base_price": )" + std::to_string(Good.BasePrice) + " }";
  }
  return Json + " ], ";
}

// a count of each of TestGoods: none, but for each good and amount in Each
inline ResourceCounts Rates(
    std::initializer_list<std::pair<std::size_t, int32_t>> Each = {}) {
  ResourceCounts Counts(TestGoods().size(), 0);
  for (const auto& [Good, Amount] : Each) Counts[Good] = Amount;
  return Counts;
}

// a class's needs: each of Rates' goods a basic need of its own
inline Strata Basic(const ResourceCounts& Rates) {
  Strata Needs;
  for (std::size_t r = 0; r < Rates.size(); ++r) {
    if (Rates[r] > 0) {
      Needs[0].push_back({{static_cast<int32_t>(r)}, Rates[r]});
    }
  }
  return Needs;
}

// savings enough for a class to buy all it needs in any test
inline constexpr int64_t kRich = int64_t{1} << 50;
