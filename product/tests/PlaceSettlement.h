// Copyright (c) 2026 Henry Frodsham
#pragma once
#include "sim/Globe.h"
#include "sim/PlacementSurvey.h"
#include "ui/InteractionWheel.h"

// ground on Tile at At, as the cursor finds it
inline GlobeRayHit GroundHit(uint32_t Tile, const Vec3& At,
                             BiomeType Biome = BiomeType::Plains) {
  GlobeRayHit Hit;
  Hit.DidHit = true;
  Hit.TileID = Tile;
  Hit.HitPoint = At;
  Hit.HitBiome = Biome;
  return Hit;
}

// the simulation's answer for At, in a test with no simulation or no globe
// to ask
inline PlacementSurveyEvent SurveyOf(
    const Vec3& At, PlacementProblem Problem = PlacementProblem::None) {
  PlacementSurveyEvent Found;
  Found.Position = At;
  Found.Problem = Problem;
  Found.Biome = BiomeType::Plains;
  return Found;
}

// after CITY or VILLAGE was pressed: the player clicks At, the simulation
// says it will do, and they confirm it
inline void LockSpot(InteractionWheel* Wheel, const Vec3& At,
                     BiomeType Biome = BiomeType::Plains) {
  Wheel->ConfirmSpot(GroundHit(1, At, Biome));
  Wheel->ApplyPlacementSurvey(SurveyOf(At));
  Wheel->OnSettlementConfirmed();
}
