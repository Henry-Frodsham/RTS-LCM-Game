// Copyright (c) 2026 Henry Frodsham
#define STB_TRUETYPE_IMPLEMENTATION
#include "UiFont.h"

#include <stb_truetype.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

std::filesystem::path UiFont::DefaultPath() {
  return std::filesystem::current_path() / "resources" / "font" /
         "verdana.ttf";
}

bool UiFont::Load(const std::filesystem::path& TtfFile, std::string* Error) {
  std::ifstream In(TtfFile, std::ios::binary);
  const std::vector<unsigned char> Bytes((std::istreambuf_iterator<char>(In)),
                                         std::istreambuf_iterator<char>());
  stbtt_fontinfo Face;
  if (Bytes.empty() ||
      !stbtt_InitFont(&Face, Bytes.data(),
                      stbtt_GetFontOffsetForIndex(Bytes.data(), 0))) {
    if (Error != nullptr) {
      *Error = TtfFile.string() + " could not be read as a TrueType font";
    }
    return false;
  }

  // Ogre sets the face's character size to Size points at Resolution dpi,
  // which is this many pixels to the em
  const float PixelsPerEm =
      static_cast<float>(kSize) * static_cast<float>(kResolution) / 72.f;
  const float Scale = stbtt_ScaleForMappingEmToPixels(&Face, PixelsPerEm);

  // Ogre's "max height": the largest 2 * rows - bearing over every glyph it
  // renders, rows being the glyph's height and bearing how far its top sits
  // above the baseline, in pixels. the font's hinting puts a glyph's top and
  // bottom on whole pixels, so they are rounded here before they are used
  float MaxHeight = 0.f;
  std::array<float, 256> Pixels{};
  for (int Code = kFirstRendered; Code <= kLastRendered; ++Code) {
    int X0 = 0, Y0 = 0, X1 = 0, Y1 = 0;
    if (stbtt_GetCodepointBox(&Face, Code, &X0, &Y0, &X1, &Y1)) {
      const float Top = std::round(static_cast<float>(Y1) * Scale);
      const float Bottom = std::round(static_cast<float>(Y0) * Scale);
      MaxHeight = std::max(MaxHeight, 2.f * (Top - Bottom) - Top);
    }

    int AdvanceWidth = 0, LeftBearing = 0;
    stbtt_GetCodepointHMetrics(&Face, Code, &AdvanceWidth, &LeftBearing);
    // a hinted advance is a whole number of pixels
    Pixels[Code] = std::round(static_cast<float>(AdvanceWidth) * Scale);
  }
  if (MaxHeight <= 0.f) {
    if (Error != nullptr) {
      *Error = TtfFile.string() + " has no glyphs to measure";
    }
    return false;
  }

  Advances.fill(0.f);
  for (int Code = kFirst; Code <= kLast; ++Code) {
    Advances[Code] = Pixels[Code] / MaxHeight;
  }
  Loaded = true;
  return true;
}

float UiFont::Advance(unsigned char Character) const {
  if (Character < kFirst || Character > kLast) {
    return Advances['0'];
  }
  return Advances[Character];
}

float UiFont::MeasureWidth(const std::string& Caption, float CharHeight,
                           float Aspect) const {
  if (!Loaded || Aspect <= 0.f) {
    return 0.f;
  }
  float Total = 0.f;
  for (char Character : Caption) {
    Total += Advance(static_cast<unsigned char>(Character));
  }
  // a relative width is a share of the viewport's width, the character
  // height a share of its height
  return Total * CharHeight / Aspect;
}
