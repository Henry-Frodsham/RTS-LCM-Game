// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>

#include <entt/entt.hpp>

#include "sim/Biome.h"
#include "sim/CityPopulation.h"

class Globe;

// what a city's people gather from the land around it. counted in whole
// units, and worked towards in integers, so every lockstep simulation agrees
// on them (StateHash.cpp). docs/CityEconomy.md has what is still to come
enum class ResourceType : uint8_t {
  Wood,
  Stone,
  Iron,
  Meat,
  Bones,
  Fur,
  Count
};

inline constexpr std::size_t kResourceCount =
    static_cast<std::size_t>(ResourceType::Count);
inline constexpr std::size_t kBiomeCount =
    static_cast<std::size_t>(BiomeType::Count);

// each resource's key in resources/entities/blueprints.json, its label in the
// city's market window, and the class that gathers it, in ResourceType order
struct ResourceInfo {
  const char* Key;
  const char* Label;
  SocialClass GatheredBy;
};
inline constexpr std::array<ResourceInfo, kResourceCount> kResources = {{
    {"wood", "Wood", SocialClass::Unskilled},
    {"stone", "Stone", SocialClass::Unskilled},
    {"iron", "Iron", SocialClass::Unskilled},
    {"meat", "Meat", SocialClass::Garrison},
    {"bones", "Bones", SocialClass::Garrison},
    {"fur", "Fur", SocialClass::Garrison},
}};

using ResourceCounts = std::array<int32_t, kResourceCount>;
// tiles of each biome, in BiomeType order
using BiomeCounts = std::array<int32_t, kBiomeCount>;

// what a city's blueprint says its land yields. its land is its own tile and
// every tile within Rings steps of it. Yields[biome][resource] is the units a
// minute 100 of the resource's gatherers bring in from land all of that
// biome; land of several biomes yields their average, weighed by tiles
struct GatheringSpec {
  int32_t Rings = 0;
  std::array<ResourceCounts, kBiomeCount> Yields{};
};

struct CityStockComponent {
  ResourceCounts Stock{};
  // per resource: work towards the next unit, and the work one gatherer adds
  // a tick. a unit takes WorkPerUnit; 0 never gathers anything
  std::array<int64_t, kResourceCount> Progress{};
  std::array<int64_t, kResourceCount> Richness{};
  int64_t WorkPerUnit = 0;
};

// the tiles within Rings steps of Tile, Tile among them, by biome. none for
// an invalid tile
BiomeCounts LandAround(const Globe& World, uint32_t Tile, int32_t Rings);

// an empty stock, gathering from Land as Spec says it yields
CityStockComponent StartingStock(const GatheringSpec& Spec,
                                 const BiomeCounts& Land);

// one tick of gathering for every city, by the heads it has this tick
void GatherResources(entt::registry* Registry);
