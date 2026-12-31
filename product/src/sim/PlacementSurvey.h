// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "engine/core/SimMath.h"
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

// a good, by label, a settlement could make from the ground at a spot. Levels
// is the most levels the land allows the buildings that make it, none where
// it can't be made and kNoLevelCap for a village's specialisation, which has
// no such limit. Richness is the percent of their normal output the ground
// gives them, averaged over those levels
struct PlacementResource {
  std::string Good;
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
  // every good the settlement could make on some ground, always in the same
  // order, whether or not it can here
  std::vector<PlacementResource> Resources;
  bool Valid() const { return Problem == PlacementProblem::None; }
};
