// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <cstdint>
#include <filesystem>  // NOLINT(build/c++17)
#include <string>
#include <vector>

struct stbtt_fontinfo;

// the overlay font, read with stb_truetype: each glyph's advance, for
// measuring captions, and an atlas of the glyphs, for drawing them.
//
// an advance is a fraction of the character height, as Ogre's Font gives
// it: Ogre renders the face at Size points and Resolution dpi, and divides
// each glyph's advance in pixels by the tallest glyph it rendered (worked out
// its own peculiar way, copied in UiFont.cpp). doing the same here keeps a
// caption the width it was when Ogre measured it.
//
// the atlas is cut the way Ogre's font texture was: each glyph has a cell
// as wide as its advance and as tall as that "tallest glyph", with the glyph
// drawn in it so that the tallest glyph's top is the top of the cell. a
// glyph is drawn by stretching its whole cell over a quad as tall as the
// character height and Advance() of that wide, which is how Ogre drew text
struct UiGlyph {
  float U0 = 0.f, V0 = 0.f, U1 = 0.f, V1 = 0.f;
};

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

  // the cell Character is drawn from, in the atlas's 0 to 1 texture space.
  // false for a character that draws nothing: a space, or anything outside
  // printable ASCII
  bool Glyph(unsigned char Character, UiGlyph* Out) const;

  // one byte of coverage per texel, AtlasWidth() to a row
  const std::vector<uint8_t>& AtlasPixels() const { return Atlas; }
  int AtlasWidth() const { return AtlasW; }
  int AtlasHeight() const { return AtlasH; }

  static std::filesystem::path DefaultPath();

 private:
  void BakeAtlas(const stbtt_fontinfo& Face, float Scale,
                 float MaxHeight, const std::array<float, 256>& Pixels);

  // the glyphs Ogre rendered, which its height is taken over
  static constexpr int kFirstRendered = 33;
  static constexpr int kLastRendered = 166;
  // the ones measured here
  static constexpr int kFirst = 33;
  static constexpr int kLast = 126;
  std::array<float, 256> Advances{};
  std::array<UiGlyph, 256> Glyphs{};
  std::vector<uint8_t> Atlas;
  int AtlasW = 0;
  int AtlasH = 0;
  bool Loaded = false;
};
