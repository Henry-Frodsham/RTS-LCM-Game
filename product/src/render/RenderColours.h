// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>

// a colour, and the flat UI colours Ogre's material scripts held
// (resources/simple/mat). what the game's scene is drawn in is SceneColours.h
struct Rgba {
  float R = 1.f;
  float G = 1.f;
  float B = 1.f;
  float A = 1.f;
  bool operator==(const Rgba&) const = default;
};

namespace RenderColours {
// a UI material's colour by its name ("RED", "BLUE" ...) or as hex, "#RRGGBB"
// or "#RRGGBBAA". false, leaving Out alone, for anything else
bool FlatColour(const std::string& Material, Rgba* Out);
}  // namespace RenderColours
