// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <doctest/doctest.h>

#include <optional>
#include <string>

#include "sim/EntityBlueprints.h"

// a catalogue written out here rather than read from resources/entities, so
// a change to the game's blueprints can't change what these tests mean. it
// has the same shape as the game's: a city anyone can found, which trains a
// land unit and a boat, and a land unit that trains nothing. "wall" is a
// city nobody can destroy, for the tests that need one
inline constexpr const char* kTestCatalogueJson = R"({
  "destroy_label": "DES",
  "found_without_selection": [ "city" ],
  "blueprints": [
    { "name": "city", "label": "CITY", "archetype": "city",
      "mesh": "city.gltf", "biomes": [ "Plains", "Forest" ],
      "pick_radius": 0.02, "pick_height": 0.03, "destroyable": true,
      "units_per_minute": 30, "trains": [ "unit", "boat" ] },
    { "name": "unit", "label": "UNIT", "archetype": "unit",
      "mesh": "unit.gltf", "biomes": [ "Plains", "Forest" ],
      "pick_radius": 0.01, "pick_height": 0.1, "destroyable": true,
      "health": 100, "range": 0.1, "power": 25, "speed": 0.3 },
    { "name": "boat", "label": "BOAT", "archetype": "unit",
      "mesh": "boat.gltf", "biomes": [ "Ocean" ],
      "pick_radius": 0.015, "pick_height": 0.05, "destroyable": true,
      "health": 80, "range": 0.2, "power": 10, "speed": 0.5 },
    { "name": "wall", "label": "WALL", "archetype": "city",
      "mesh": "city.gltf", "biomes": [ "Plains" ],
      "pick_radius": 0.02, "pick_height": 0.03,
      "units_per_minute": 0 }
  ]
})";

inline EntityCatalogue TestCatalogue() {
  std::string Why;
  std::optional<EntityCatalogue> Catalogue =
      EntityCatalogue::Parse(kTestCatalogueJson, &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  return *Catalogue;
}
