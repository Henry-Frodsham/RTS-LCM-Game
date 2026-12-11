// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

#include "sim/Biome.h"

class Globe;

// the goods a city's workers bring in, make and use up (CityJobs.h).
// counted in whole units, and worked towards in integers, so every lockstep
// simulation agrees on them (StateHash.cpp). docs/CityEconomy.md has what
// is still to come
enum class ResourceType : uint8_t {
  Wood,
  Stone,
  Iron,
  Meat,
  Bones,
  Fur,
  Tools,
  Weapons,
  Armour,
  Count
};

inline constexpr std::size_t kResourceCount =
    static_cast<std::size_t>(ResourceType::Count);
inline constexpr std::size_t kBiomeCount =
    static_cast<std::size_t>(BiomeType::Count);

// each resource's key in resources/entities/blueprints.json, its label in
// the city's market window and its price when supply meets demand, in
// ResourceType order
struct ResourceInfo {
  const char* Key;
  const char* Label;
  int32_t BasePrice;
};
inline constexpr std::array<ResourceInfo, kResourceCount> kResources = {{
    {"wood", "Wood", 10},
    {"stone", "Stone", 10},
    {"iron", "Iron", 25},
    {"meat", "Meat", 15},
    {"bones", "Bones", 5},
    {"fur", "Fur", 20},
    {"tools", "Tools", 60},
    {"weapons", "Weapons", 100},
    {"armour", "Armour", 120},
}};

using ResourceCounts = std::array<int32_t, kResourceCount>;
// tiles of each biome, in BiomeType order
using BiomeCounts = std::array<int32_t, kBiomeCount>;

struct CityStockComponent {
  ResourceCounts Stock{};
  // per resource, the work towards the next unit made, and towards the next
  // unit used up (CityJobs.h)
  std::array<int64_t, kResourceCount> Progress{};
  std::array<int64_t, kResourceCount> Used{};
  // as of the last tick of work, in hundredths a minute: what the city's
  // workers made of each resource, and what its filled jobs wanted of it,
  // whether or not they got it. and each one's price on its market
  ResourceCounts Supply{};
  ResourceCounts Demand{};
  ResourceCounts Prices{};
};

// a city's market as its player sees it (CityResourcesEvent)
struct MarketReport {
  ResourceCounts Stock{};
  ResourceCounts Supply{};
  ResourceCounts Demand{};
  ResourceCounts Prices{};
  bool operator==(const MarketReport&) const = default;
};

// a price moves from Base with demand over supply, no lower than a quarter
// of it and no higher than four times it. a stock counts towards supply as
// though it were sold off over kStockMinutes
inline constexpr int32_t kPriceSwing = 4;
inline constexpr int32_t kStockMinutes = 10;

// the price of a good worth Base, with Supply and Demand a minute (in
// hundredths) and Stock units kept. Base with neither supply, stock nor
// demand; the most with demand and nothing to meet it; the least with
// supply and no demand
int32_t MarketPrice(int32_t Base, int32_t Supply, int32_t Demand,
                    int32_t Stock);

// the tiles within Rings steps of Tile, Tile among them, by biome. none for
// an invalid tile
BiomeCounts LandAround(const Globe& World, uint32_t Tile, int32_t Rings);
