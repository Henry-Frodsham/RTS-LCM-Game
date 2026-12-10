// Copyright (c) 2025 Henry Frodsham
#pragma once

#include <string>
#include <utility>
#include <vector>

// defines ticker behaviour where new units are produced, stored in units per
// minute, and what the entity can train: each name in Trains is a blueprint
// (EntityBlueprints.h) the interaction wheel offers while it is selected.
// one with nothing in Trains still produces, and offers nothing
struct ProducesUnitsComponent {
  int NumPerMinute;
  std::vector<std::string> Trains;
  explicit ProducesUnitsComponent(int NPM,
                                  std::vector<std::string> CanTrain = {})
      : NumPerMinute(NPM), Trains(std::move(CanTrain)) {}
};
