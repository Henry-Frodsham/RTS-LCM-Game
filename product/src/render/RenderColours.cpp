// Copyright (c) 2026 Henry Frodsham
#include "render/RenderColours.h"

#include <cctype>
#include <string>
#include <unordered_map>

namespace {
// "#RRGGBB" or "#RRGGBBAA", any case. false for anything else
bool ParseHex(const std::string& Text, Rgba* Out) {
  if ((Text.size() != 7 && Text.size() != 9) || Text[0] != '#') {
    return false;
  }
  float Channels[4] = {1.f, 1.f, 1.f, 1.f};
  for (size_t I = 1; I < Text.size(); I += 2) {
    if (!std::isxdigit(static_cast<unsigned char>(Text[I])) ||
        !std::isxdigit(static_cast<unsigned char>(Text[I + 1]))) {
      return false;
    }
    Channels[I / 2] =
        static_cast<float>(std::stoi(Text.substr(I, 2), nullptr, 16)) / 255.f;
  }
  if (Out != nullptr) {
    *Out = {Channels[0], Channels[1], Channels[2], Channels[3]};
  }
  return true;
}
}  // namespace

namespace RenderColours {

bool FlatColour(const std::string& Material, Rgba* Out) {
  if (!Material.empty() && Material[0] == '#') {
    return ParseHex(Material, Out);
  }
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
