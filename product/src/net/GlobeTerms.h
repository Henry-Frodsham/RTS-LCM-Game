// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <optional>
#include <vector>

// the globe a match is played on, which every machine builds the same. a
// match's terms carry it as bytes (MatchSettings::GameTerms)
struct GlobeTerms {
  uint32_t Seed = 0;
  uint32_t Subdivisions = 0;
  float Radius = 0.f;
  bool operator==(const GlobeTerms&) const = default;
};

std::vector<uint8_t> EncodeGlobeTerms(const GlobeTerms& Terms);
// nothing for bytes that are too few or too many
std::optional<GlobeTerms> DecodeGlobeTerms(const std::vector<uint8_t>& Bytes);
