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
//   catalogue lets a player found on their own. a unit goes on the ground
//   the player last clicked, a city where they then place it
//   (InteractionWheel::BeginSettlement)
// - Destroy: at least one selected entity is a DestroyableComponent
// - Road: a selected city of the player's can build roads
//   (CityRoadsComponent), to an end the player then picks on the ground
//   (InteractionWheel::BeginRoadPlacement)
// - Village: the player's tab city may found another village
//   (FoundVillageCommand), where they then place it, in one of Choices that
//   suits the ground (VillagePrompt)
enum class WheelActionKind : uint8_t { Spawn, Destroy, Road, Village };

// a specialisation a village may be founded with: its building's name and
// label, and the biomes it may stand on
struct VillageChoice {
  std::string Name;
  std::string Label;
  std::vector<BiomeType> Biomes;
  bool operator==(const VillageChoice&) const = default;
};

struct WheelOption {
  WheelActionKind Kind = WheelActionKind::Destroy;
  std::string Label;

  // Spawn only: the blueprint, which of the player's allowances placing it
  // spends, and the biomes it may be placed on, so the wheel can refuse a
  // placement without spending one
  std::string Blueprint;
  EntityArchetype Archetype = EntityArchetype::Unit;
  std::vector<BiomeType> Biomes;
  // and what placing one costs (EntityBlueprint::Cost). a village's
  // blueprint, biomes and cost are these too
  int64_t Cost = 0;

  // Village only: what it may specialise in
  std::vector<VillageChoice> Choices;

  bool operator==(const WheelOption& Other) const {
    return Kind == Other.Kind && Label == Other.Label &&
           Blueprint == Other.Blueprint && Archetype == Other.Archetype &&
           Biomes == Other.Biomes && Cost == Other.Cost &&
           Choices == Other.Choices;
  }
};
