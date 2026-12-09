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

// DejaVu Sans, vendored in Vendor/DejaVuFonts with its licence and copied
// here by the build. a placeholder until the UI gets a font chosen for it:
// it is free to ship in a commercial game, which Verdana was not
std::filesystem::path UiFont::DefaultPath() {
  return std::filesystem::current_path() / "resources" / "font" /
         "DejaVuSans.ttf";
}

bool UiFont::Load(const std::filesystem::path& TtfFile, std::string* Error) {
  Loaded = false;
  std::ifstream In(TtfFile, std::ios::binary);
  const std::vector<unsigned char> Bytes((std::istreambuf_iterator<char>(In)),
                                         std::istreambuf_iterator<char>());
  stbtt_fontinfo Face;
  // the offset is -1 for bytes that aren't a font file at all, and
  // stbtt_InitFont would read before the buffer if handed it. under 12
  // bytes there isn't even a font header to look at
  const int Offset =
      Bytes.size() < 12 ? -1 : stbtt_GetFontOffsetForIndex(Bytes.data(), 0);
  if (Offset < 0 || !stbtt_InitFont(&Face, Bytes.data(), Offset)) {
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

  BakeAtlas(Face, Scale, MaxHeight, Pixels);
  Loaded = true;
  return true;
}

// Ogre's font texture, cut the same way: a cell per glyph, as wide as its
// advance and MaxHeight tall, with every glyph's baseline the tallest glyph's
// top below the cell's top. cells are packed in rows, a texel apart
void UiFont::BakeAtlas(const stbtt_fontinfo& Face, float Scale,
                       float MaxHeight, const std::array<float, 256>& Pixels) {
  // how far the tallest glyph's top stands above the baseline
  int MaxBearing = 0;
  for (int Code = kFirstRendered; Code <= kLastRendered; ++Code) {
    int X0 = 0, Y0 = 0, X1 = 0, Y1 = 0;
    stbtt_GetCodepointBitmapBox(&Face, Code, Scale, Scale, &X0, &Y0, &X1, &Y1);
    MaxBearing = std::max(MaxBearing, -Y0);
  }

  constexpr int kAtlasWidth = 512;
  constexpr int kGap = 1;
  const int CellHeight = static_cast<int>(std::ceil(MaxHeight));

  // where each glyph's cell goes, and how wide it is to fit its bitmap
  struct Cell {
    int X = 0, Y = 0, Width = 0;
  };
  std::array<Cell, 256> Cells{};
  int PenX = 0, PenY = 0;
  for (int Code = kFirst; Code <= kLast; ++Code) {
    int X0 = 0, Y0 = 0, X1 = 0, Y1 = 0;
    stbtt_GetCodepointBitmapBox(&Face, Code, Scale, Scale, &X0, &Y0, &X1, &Y1);
    const int Width =
        std::max(static_cast<int>(Pixels[Code]), std::max(X0, 0) + (X1 - X0));
    if (PenX + Width > kAtlasWidth) {
      PenX = 0;
      PenY += CellHeight + kGap;
    }
    Cells[Code] = {PenX, PenY, Width};
    PenX += Width + kGap;
  }
  int Height = 1;
  while (Height < PenY + CellHeight) {
    Height *= 2;
  }

  AtlasW = kAtlasWidth;
  AtlasH = Height;
  Atlas.assign(static_cast<size_t>(AtlasW) * AtlasH, 0);
  Glyphs.fill(UiGlyph{});

  std::vector<unsigned char> Bitmap;
  for (int Code = kFirst; Code <= kLast; ++Code) {
    const Cell& At = Cells[Code];
    int X0 = 0, Y0 = 0, X1 = 0, Y1 = 0;
    stbtt_GetCodepointBitmapBox(&Face, Code, Scale, Scale, &X0, &Y0, &X1, &Y1);
    const int W = X1 - X0;
    const int H = Y1 - Y0;
    if (W > 0 && H > 0) {
      Bitmap.assign(static_cast<size_t>(W) * H, 0);
      stbtt_MakeCodepointBitmap(&Face, Bitmap.data(), W, H, W, Scale, Scale,
                                Code);
      // the bitmap's top is its bearing below the tallest glyph's top
      const int Left = At.X + std::max(X0, 0);
      const int Top = At.Y + (MaxBearing + Y0);
      for (int Row = 0; Row < H; ++Row) {
        const int Y = Top + Row;
        if (Y < At.Y || Y >= At.Y + CellHeight || Y >= AtlasH) continue;
        for (int Col = 0; Col < W; ++Col) {
          const int X = Left + Col;
          if (X >= AtlasW) continue;
          Atlas[static_cast<size_t>(Y) * AtlasW + X] =
              Bitmap[static_cast<size_t>(Row) * W + Col];
        }
      }
    }
    // the cell spans the advance, as Ogre's glyph texture coordinates did
    const float InvW = 1.f / static_cast<float>(AtlasW);
    const float InvH = 1.f / static_cast<float>(AtlasH);
    Glyphs[Code] = {static_cast<float>(At.X) * InvW,
                    static_cast<float>(At.Y) * InvH,
                    (static_cast<float>(At.X) + Pixels[Code]) * InvW,
                    (static_cast<float>(At.Y) + MaxHeight) * InvH};
  }
}

bool UiFont::Glyph(unsigned char Character, UiGlyph* Out) const {
  if (!Loaded || Character < kFirst || Character > kLast) {
    return false;
  }
  if (Out != nullptr) {
    *Out = Glyphs[Character];
  }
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
