// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <doctest/doctest.h>

#include <fstream>
#include <iterator>
#include <optional>
#include <string>

#include "sim/ECSHelper.h"
#include "sim/EntityBlueprints.h"
#include "sim/WorldManager.h"

// gives World the game's blueprints with cities as near each other as they
// like: TestGlobe is so few tiles round that the game's own spacing would
// leave it one city, and no trade
inline void AllowCloseCities(WorldManager* World) {
  std::ifstream File(EntityCatalogue::DefaultPath());
  std::string Text((std::istreambuf_iterator<char>(File)),
                   std::istreambuf_iterator<char>());
  const std::string Key = "\"city_spacing\": ";
  const std::size_t At = Text.find(Key);
  REQUIRE_NE(At, std::string::npos);
  const std::size_t Value = At + Key.size();
  Text.replace(Value, Text.find(',', Value) - Value, "0");
  std::string Why;
  const std::optional<EntityCatalogue> Read =
      EntityCatalogue::Parse(Text, &Why);
  REQUIRE_MESSAGE(Read.has_value(), Why);
  World->CompFactory->SetCatalogue(*Read);
}
