// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <filesystem>  // NOLINT(build/c++17)
#include <string>
#include <vector>

// the overlay font's glyph advances, read with stb_truetype rather than by
// Ogre, so text can be measured (and later drawn) without it.
//
// an advance is a fraction of the character height, as Ogre's Font gives
// it: Ogre renders the face at Size points and Resolution dpi, and divides
// each glyph's advance in pixels by the tallest glyph it rendered (worked out
// its own peculiar way, copied in UiFont.cpp). doing the same here keeps a
// caption the width it was when Ogre measured it
class UiFont {
 public:
  // what OverlayController::InitFont asked Ogre for
  static constexpr int kSize = 24;
  static constexpr int kResolution = 96;

  bool Load(const std::filesystem::path& TtfFile, std::string* Error);
  bool IsLoaded() const { return Loaded; }

  // a glyph's advance as a fraction of the character height, for printable
  // ASCII. a space takes a zero's, as Ogre's text area does, and so does
  // anything else (Ogre gave codes past ASCII a fallback width of its own)
  float Advance(unsigned char Character) const;

  // how wide Caption is in a viewport's relative space, at CharHeight (also
  // relative), on a viewport Aspect (width over height) wide: the arithmetic
  // Ogre's TextAreaOverlayElement lays a caption out with
  float MeasureWidth(const std::string& Caption, float CharHeight,
                     float Aspect) const;

  static std::filesystem::path DefaultPath();

 private:
  // the glyphs Ogre rendered, which its height is taken over
  static constexpr int kFirstRendered = 33;
  static constexpr int kLastRendered = 166;
  // the ones measured here
  static constexpr int kFirst = 33;
  static constexpr int kLast = 126;
  std::array<float, 256> Advances{};
  bool Loaded = false;
};
