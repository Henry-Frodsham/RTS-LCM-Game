// Copyright (c) 2025 Henry Frodsham
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "engine/core/Utf8Text.h"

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

// the name a city's founder gave it, shown on its banner and its management
// tab. at most kMaxCityNameLength characters (see CleanCityName)
struct CityNameComponent {
  std::string Name;
  explicit CityNameComponent(std::string N) : Name(std::move(N)) {}
};

inline constexpr size_t kMaxCityNameLength = 24;

// Typed as a city's name: cut to kMaxCityNameLength characters, with any
// control characters dropped. a peer's command is cleaned as well as the
// founder's prompt, so every simulation names the city alike
inline std::string CleanCityName(const std::string& Typed) {
  std::string Printable;
  for (const char C : Typed) {
    if (static_cast<unsigned char>(C) >= 0x20 && C != 0x7F) {
      Printable.push_back(C);
    }
  }
  return Utf8AppendWithin("", Printable, kMaxCityNameLength);
}
