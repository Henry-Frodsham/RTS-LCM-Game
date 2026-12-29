// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/SimMath.h"
#include "sim/Biome.h"

// why a city or village can't be placed where a player wants it, in the
// order they are looked for: None where it can
enum class PlacementProblem : uint8_t {
  None,
  // no city of the player's to found the village from, or it has all it may
  NoCity,
  NoSlot,
  // the ground's biome, or water under a village's zone
  BadGround,
  TouchesSea,
  TooFar,
  // another settlement's zone in the way, or, for a city, another city
  // nearer than its blueprint's CitySpacing
  Crowded,
  NearCity,
  // the parent hasn't the heads to spare, or the player the money
  NoSettlers,
  Unaffordable
};

// what a settlement could make from the ground at a spot: the goods, by
// label, of one of its buildings. Levels is the most levels the land allows
// that building, and Richness the percent of its normal output the ground
// gives. a village's specialisation has no such limit: Levels is 0
struct PlacementResource {
  std::string Goods;
  int32_t Levels = 0;
  int32_t Richness = 100;
  bool operator==(const PlacementResource&) const = default;
};

// the simulation's answer to a PreviewSettlementCommand, for the player's
// prompt (SettlementPrompt). Position is the one asked about, so an answer
// that arrives after the cursor has moved on can be told from the latest
struct PlacementSurveyEvent {
  Vec3 Position = Vec3::Zero();
  PlacementProblem Problem = PlacementProblem::None;
  BiomeType Biome = BiomeType::Ocean;
  bool Coast = false;
  int64_t Cost = 0;
  // most levels first
  std::vector<PlacementResource> Resources;
  bool Valid() const { return Problem == PlacementProblem::None; }
};
