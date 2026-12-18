// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "sim/Biome.h"
#include "sim/EntityBlueprints.h"

// one button on a player's interaction wheel. the simulation works out which
// buttons a player gets from the components on what they have selected
// (ECSHelper::WheelOptionsFor) and sends them with every SelectionResult, so
// the wheel never offers something the selection can't do and never has to
// read the registry to find out:
// - Spawn: a blueprint one of the selected entities trains
//   (ProducesUnitsComponent::Trains), or, with nothing selected, one the
//   catalogue lets a player found on their own
// - Destroy: at least one selected entity is a DestroyableComponent
// - Road: a selected city of the player's can build roads
//   (CityRoadsComponent), to an end the player then picks on the ground
//   (InteractionWheel::BeginRoadPlacement)
enum class WheelActionKind : uint8_t { Spawn, Destroy, Road };

struct WheelOption {
  WheelActionKind Kind = WheelActionKind::Destroy;
  std::string Label;

  // Spawn only: the blueprint, which of the player's allowances placing it
  // spends, and the biomes it may be placed on, so the wheel can refuse a
  // placement without spending one
  std::string Blueprint;
  EntityArchetype Archetype = EntityArchetype::Unit;
  std::vector<BiomeType> Biomes;
  // and what placing one costs (EntityBlueprint::Cost)
  int64_t Cost = 0;

  bool operator==(const WheelOption& Other) const {
    return Kind == Other.Kind && Label == Other.Label &&
           Blueprint == Other.Blueprint && Archetype == Other.Archetype &&
           Biomes == Other.Biomes && Cost == Other.Cost;
  }
};
