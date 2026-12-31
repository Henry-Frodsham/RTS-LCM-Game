// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>

#include "engine/render/RenderColours.h"

// the colours of this game's scene: the uniforms the owner-aware shaders are
// given, in place of the Ogre materials that picked their fragment program
namespace SceneColours {
// the owned colour vs_unit takes per instance: what the owner sees, white
// normally (WHITE) and red while selected (RED_UNIT). everyone else sees the
// shader's dark red
inline Rgba OwnedUnitColour(const std::string& Material) {
  if (Material == "RED_UNIT") {
    return {1.f, 0.f, 0.f, 1.f};
  }
  return {1.f, 1.f, 1.f, 1.f};
}

// fs_owner_only's u_colour
inline constexpr Rgba kFacingArrow{1.f, 0.85f, 0.1f, 1.f};
inline constexpr Rgba kPathPreview{0.1f, 0.1f, 0.8f, 1.f};
// a selected city's zone line, faint
inline constexpr Rgba kCityZone{0.9f, 0.1f, 0.1f, 0.4f};
// the settlement a player is placing, where it may stand and where it can't
inline constexpr Rgba kPlacementValid{0.2f, 0.85f, 0.35f, 0.5f};
inline constexpr Rgba kPlacementInvalid{0.95f, 0.15f, 0.1f, 0.5f};
// the roads a player has laid, which only they see
inline constexpr Rgba kRoad{0.55f, 0.4f, 0.2f, 1.f};
// a city's houses, as vs_unit draws them for every viewer
inline constexpr Rgba kHouse{0.45f, 0.3f, 0.15f, 1.f};
// what a player sees of a unit they don't own, as vs_unit has it
inline constexpr Rgba kForeignUnit{0.2f, 0.04f, 0.04f, 1.f};
}  // namespace SceneColours
