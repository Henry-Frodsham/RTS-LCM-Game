// Copyright (c) 2026 Henry Frodsham
#pragma once

#include <cstdint>

enum class BiomeType : uint8_t {
  Ocean,
  Plains,
  Forest,
  Desert,
  Tundra,
  Mountain,
  Count
};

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
