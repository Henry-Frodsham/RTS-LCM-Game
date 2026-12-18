// Copyright (c) 2026 Henry Frodsham
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string_view>
#include <vector>

enum class BiomeType : uint8_t {
  Ocean,
  Plains,
  Forest,
  Desert,
  Tundra,
  Mountain,
  Ice,  // polar caps, over land and sea alike
  Jungle,  // hot and wet
  Swamp,   // low and very wet
  Steppe,  // dry grassland, the fringe of a desert
  Hills,   // the foothills below a mountain
  Count
};

// each biome's name in the JSON resources, in BiomeType order
inline constexpr std::array<std::string_view,
                            static_cast<std::size_t>(BiomeType::Count)>
    kBiomeNames = {"Ocean", "Plains", "Forest", "Desert", "Tundra", "Mountain",
                   "Ice",   "Jungle", "Swamp",  "Steppe", "Hills"};

inline std::optional<BiomeType> BiomeFromName(std::string_view Name) {
  for (std::size_t i = 0; i < kBiomeNames.size(); ++i) {
    if (kBiomeNames[i] == Name) return static_cast<BiomeType>(i);
  }
  return std::nullopt;
}

// every biome there is, for what may stand anywhere
inline std::vector<BiomeType> AllBiomes() {
  std::vector<BiomeType> All;
  for (std::size_t i = 0; i < kBiomeNames.size(); ++i) {
    All.push_back(static_cast<BiomeType>(i));
  }
  return All;
}

// how hard a biome is to cross: a mover's speed is divided by it, and the
// pathfinder weighs each step by it so routes skirt slow ground. kept in code
// rather than config so every machine in a lockstep match agrees on it
constexpr float BiomeTravelCost(BiomeType Biome) {
  switch (Biome) {
    case BiomeType::Ice:
      return 4.f;
    case BiomeType::Swamp:
      return 3.f;
    case BiomeType::Jungle:
      return 2.f;
    case BiomeType::Hills:
      return 1.5f;
    default:
      return 1.f;
  }
}

// one bit per BiomeType, so "can this go there" is a single AND
using BiomeMask = uint32_t;

constexpr BiomeMask BiomeBit(BiomeType Biome) {
  return BiomeMask{1} << static_cast<uint8_t>(Biome);
}

// false for a value outside the enum rather than testing a stray bit
constexpr bool MaskAllows(BiomeMask Mask, BiomeType Biome) {
  return static_cast<uint8_t>(Biome) < static_cast<uint8_t>(BiomeType::Count) &&
         (Mask & BiomeBit(Biome)) != 0;
}
