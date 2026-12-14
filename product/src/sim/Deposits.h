// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <filesystem>  // NOLINT(build/c++17)
#include <optional>
#include <string>
#include <vector>

#include "sim/Biome.h"

// patches of the map richer or poorer in one resource, read from
// resources/globe/deposits.json (DefaultDepositsPath). a building names the
// deposit it works (BuildingSpec::Deposit), and the ground round a city
// scales what that building brings in (docs/CityEconomy.md). a new deposit is
// a new entry in that file: nothing in the code names one

// the percent of a building's normal output ground with no deposit gives
inline constexpr int32_t kNeutralRichness = 100;
// a tile's richness where its biome holds none of the deposit, which is how a
// lens tells it from poor ground. not a percent: GetRichness answers neutral
inline constexpr uint8_t kNoDeposit = 255;
// the most a deposit can give, so the marker above is never a real value
inline constexpr int32_t kMaxRichness = 250;

struct DepositSpec {
  // how buildings name it, and its label on the lens
  std::string Key;
  std::string Label;
  // the lens colour of its richest ground, 0 to 1 each
  float Colour[3] = {1.f, 1.f, 1.f};
  // where it can be found
  BiomeMask Biomes = 0;
  // the size of its patches: higher is more, and smaller, of them
  float Frequency = 2.f;
  // the percent of normal output at its poorest and richest ground
  int32_t Poor = 40;
  int32_t Rich = 200;
  bool operator==(const DepositSpec&) const = default;
};

// the deposits in Json, in the order it lists them, or none and the reason in
// Error. each has a "key", a "label", a "colour" of three 0 to 1 numbers, the
// "biomes" it is found in, and optionally its "frequency" (above 0), "poor"
// and "rich" percents (poor no more than 100 and rich no less, up to
// kMaxRichness). no two share a key
std::optional<std::vector<DepositSpec>> ParseDeposits(const std::string& Json,
                                                      std::string* Error);
// ParseDeposits, from File
std::optional<std::vector<DepositSpec>> LoadDeposits(
    const std::filesystem::path& File, std::string* Error);

// resources/globe/deposits.json, under the working directory as the
// blueprints are
std::filesystem::path DefaultDepositsPath();

// the index of the deposit called Key, or -1
int32_t FindDeposit(const std::vector<DepositSpec>& Deposits,
                    const std::string& Key);

// how a lens draws ground of Richness (a raw value, as the globe stores one)
// for Deposit: from nearly black at its poorest to its own colour at its
// richest, and Base darkened where there is none to find
struct LensColour {
  float r, g, b;
};
LensColour LensColourFor(const DepositSpec& Deposit, uint8_t Richness,
                         const LensColour& Base);
