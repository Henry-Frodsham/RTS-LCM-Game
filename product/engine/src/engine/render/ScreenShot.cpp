// Copyright (c) 2026 Henry Frodsham
#include "engine/render/ScreenShot.h"

#include <algorithm>
#include <array>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

namespace {
uint32_t Crc32(const uint8_t* Data, size_t Size, uint32_t Crc = 0) {
  static const std::array<uint32_t, 256> kTable = [] {
    std::array<uint32_t, 256> Table{};
    for (uint32_t Index = 0; Index < 256; ++Index) {
      uint32_t Value = Index;
      for (int Bit = 0; Bit < 8; ++Bit) {
        Value = (Value & 1) != 0 ? 0xEDB88320u ^ (Value >> 1) : Value >> 1;
      }
      Table[Index] = Value;
    }
    return Table;
  }();
  Crc = ~Crc;
  for (size_t Index = 0; Index < Size; ++Index) {
    Crc = kTable[(Crc ^ Data[Index]) & 0xFF] ^ (Crc >> 8);
  }
  return ~Crc;
}

void PutBigEndian(std::vector<uint8_t>* Out, uint32_t Value) {
  for (int Shift = 24; Shift >= 0; Shift -= 8) {
    Out->push_back(static_cast<uint8_t>(Value >> Shift));
  }
}

void PutChunk(std::vector<uint8_t>* Out, const char (&Type)[5],
              const std::vector<uint8_t>& Body) {
  PutBigEndian(Out, static_cast<uint32_t>(Body.size()));
  const size_t From = Out->size();
  Out->insert(Out->end(), Type, Type + 4);
  Out->insert(Out->end(), Body.begin(), Body.end());
  PutBigEndian(Out, Crc32(Out->data() + From, Out->size() - From));
}
}  // namespace

bool WritePng(const std::string& Path, uint32_t Width, uint32_t Height,
              const std::vector<uint8_t>& Rgba) {
  if (Width == 0 || Height == 0 ||
      Rgba.size() != static_cast<size_t>(Width) * Height * 4) {
    return false;
  }
  // zlib's stored blocks: a filter byte of 0 then the row, for each row
  std::vector<uint8_t> Raw;
  Raw.reserve(Rgba.size() + Height);
  for (uint32_t Row = 0; Row < Height; ++Row) {
    Raw.push_back(0);
    const auto From = Rgba.begin() + static_cast<size_t>(Row) * Width * 4;
    Raw.insert(Raw.end(), From, From + static_cast<size_t>(Width) * 4);
  }
  std::vector<uint8_t> Zlib = {0x78, 0x01};
  constexpr size_t kBlock = 65535;
  uint32_t A = 1;
  uint32_t B = 0;
  for (const uint8_t Byte : Raw) {
    A = (A + Byte) % 65521;
    B = (B + A) % 65521;
  }
  for (size_t At = 0; At < Raw.size(); At += kBlock) {
    const size_t Size = std::min(kBlock, Raw.size() - At);
    const bool Last = At + Size == Raw.size();
    Zlib.push_back(Last ? 1 : 0);
    Zlib.push_back(static_cast<uint8_t>(Size & 0xFF));
    Zlib.push_back(static_cast<uint8_t>(Size >> 8));
    Zlib.push_back(static_cast<uint8_t>(~Size & 0xFF));
    Zlib.push_back(static_cast<uint8_t>((~Size >> 8) & 0xFF));
    Zlib.insert(Zlib.end(), Raw.begin() + At, Raw.begin() + At + Size);
  }
  PutBigEndian(&Zlib, (B << 16) | A);

  std::vector<uint8_t> Png = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
  std::vector<uint8_t> Header;
  PutBigEndian(&Header, Width);
  PutBigEndian(&Header, Height);
  Header.insert(Header.end(), {8, 6, 0, 0, 0});  // 8 bit RGBA, no interlace
  PutChunk(&Png, "IHDR", Header);
  PutChunk(&Png, "IDAT", Zlib);
  PutChunk(&Png, "IEND", {});
  std::ofstream File(Path, std::ios::binary | std::ios::trunc);
  File.write(reinterpret_cast<const char*>(Png.data()),
             static_cast<std::streamsize>(Png.size()));
  return File.good();
}

void ScreenShotSink::fatal(const char* FilePath, uint16_t Line,
                           bgfx::Fatal::Enum Code, const char* Text) {
  std::fprintf(stderr, "bgfx fatal %d at %s(%u): %s\n", static_cast<int>(Code),
               FilePath, Line, Text);
  std::abort();
}

void ScreenShotSink::screenShot(const char* FilePath, uint32_t Width,
                                uint32_t Height, uint32_t Pitch,
                                const void* Data, uint32_t, bool FlipY) {
  // bgfx hands over BGRA
  std::vector<uint8_t> Rgba(static_cast<size_t>(Width) * Height * 4);
  const auto* Source = static_cast<const uint8_t*>(Data);
  for (uint32_t Row = 0; Row < Height; ++Row) {
    const uint8_t* In =
        Source + static_cast<size_t>(FlipY ? Height - 1 - Row : Row) * Pitch;
    uint8_t* Out = Rgba.data() + static_cast<size_t>(Row) * Width * 4;
    for (uint32_t Pixel = 0; Pixel < Width; ++Pixel) {
      Out[Pixel * 4 + 0] = In[Pixel * 4 + 2];
      Out[Pixel * 4 + 1] = In[Pixel * 4 + 1];
      Out[Pixel * 4 + 2] = In[Pixel * 4 + 0];
      Out[Pixel * 4 + 3] = 0xFF;
    }
  }
  WritePng(FilePath, Width, Height, Rgba);
}
