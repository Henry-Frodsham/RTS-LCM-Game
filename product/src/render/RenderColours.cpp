// Copyright (c) 2026 Henry Frodsham
#include "render/RenderColours.h"

#include <string>
#include <unordered_map>

namespace RenderColours {

bool FlatColour(const std::string& Material, Rgba* Out) {
  // colour_op_ex source1 src_manual in each material, which is opaque.
  // YELLOW really is that blue: the material was always this colour
  static const std::unordered_map<std::string, Rgba> kColours = {
      {"BLACK", {0.f, 0.f, 0.f, 1.f}},     {"BLUE", {0.f, 0.f, 1.f, 1.f}},
      {"GREEN", {0.f, 1.f, 0.f, 1.f}},     {"LIGHT_BLUE", {0.f, 1.f, 1.f, 1.f}},
      {"ORANGE", {1.f, 0.5f, 0.f, 1.f}},   {"PURPLE", {1.f, 0.f, 1.f, 1.f}},
      {"RED", {1.f, 0.f, 0.f, 1.f}},       {"YELLOW", {0.1f, 0.1f, 0.8f, 1.f}},
  };
  auto Found = kColours.find(Material);
  if (Found == kColours.end()) {
    return false;
  }
  if (Out != nullptr) {
    *Out = Found->second;
  }
  return true;
}

Rgba OwnedUnitColour(const std::string& Material) {
  if (Material == "RED_UNIT") {
    return {1.f, 0.f, 0.f, 1.f};
  }
  return {1.f, 1.f, 1.f, 1.f};
}

}  // namespace RenderColours
