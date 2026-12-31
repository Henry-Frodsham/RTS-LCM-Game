// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#include "engine/render/ScreenShot.h"

namespace {
std::vector<uint8_t> Slurp(const std::string& Path) {
  std::ifstream File(Path, std::ios::binary);
  return {std::istreambuf_iterator<char>(File),
          std::istreambuf_iterator<char>()};
}

uint32_t BigEndian(const std::vector<uint8_t>& Bytes, size_t At) {
  return (static_cast<uint32_t>(Bytes[At]) << 24) |
         (static_cast<uint32_t>(Bytes[At + 1]) << 16) |
         (static_cast<uint32_t>(Bytes[At + 2]) << 8) | Bytes[At + 3];
}

std::string Temp(const std::string& Name) {
  return (std::filesystem::temp_directory_path() / Name).string();
}
}  // namespace

TEST_CASE(
    "WritePng - a small image has the PNG signature, a header that "
    "says its size, and its pixels in stored blocks") {
  const std::string Path = Temp("screenshot_test_a.png");
  std::vector<uint8_t> Pixels;
  for (uint32_t Index = 0; Index < 3 * 2; ++Index) {
    Pixels.insert(Pixels.end(),
                  {static_cast<uint8_t>(Index * 10), 20, 30, 255});
  }
  REQUIRE(WritePng(Path, 3, 2, Pixels));
  const std::vector<uint8_t> Png = Slurp(Path);
  std::filesystem::remove(Path);
  const std::vector<uint8_t> Signature = {0x89, 'P',  'N',  'G',
                                          0x0D, 0x0A, 0x1A, 0x0A};
  REQUIRE_GT(Png.size(), 60u);
  CHECK(std::equal(Signature.begin(), Signature.end(), Png.begin()));
  // IHDR: length 13, then width and height
  CHECK_EQ(BigEndian(Png, 8), 13u);
  CHECK_EQ(std::string(Png.begin() + 12, Png.begin() + 16), "IHDR");
  CHECK_EQ(BigEndian(Png, 16), 3u);
  CHECK_EQ(BigEndian(Png, 20), 2u);
  // the stored data holds each row after its filter byte
  const std::vector<uint8_t> Row = {0, 0, 20, 30, 255};
  CHECK(std::search(Png.begin(), Png.end(), Row.begin(), Row.end()) !=
        Png.end());
  CHECK_EQ(std::string(Png.end() - 8, Png.end() - 4), "IEND");
}

TEST_CASE(
    "WritePng - a large image takes several stored blocks, every "
    "byte of it kept") {
  const std::string Path = Temp("screenshot_test_b.png");
  const uint32_t Width = 200;
  const uint32_t Height = 200;  // 160 KB: three blocks
  std::vector<uint8_t> Pixels(static_cast<size_t>(Width) * Height * 4);
  for (size_t Index = 0; Index < Pixels.size(); ++Index) {
    Pixels[Index] = static_cast<uint8_t>(Index * 7);
  }
  REQUIRE(WritePng(Path, Width, Height, Pixels));
  const std::vector<uint8_t> Png = Slurp(Path);
  std::filesystem::remove(Path);
  // walks the zlib stream's blocks and rebuilds what was stored
  const size_t Idat = 8 + 25;  // after the signature and IHDR chunk
  REQUIRE_EQ(std::string(Png.begin() + Idat + 4, Png.begin() + Idat + 8),
             "IDAT");
  size_t At = Idat + 8 + 2;  // past the chunk header and zlib's two bytes
  std::vector<uint8_t> Stored;
  int Blocks = 0;
  bool Last = false;
  while (!Last) {
    Last = Png[At] == 1;
    const size_t Size = Png[At + 1] | (static_cast<size_t>(Png[At + 2]) << 8);
    Stored.insert(Stored.end(), Png.begin() + At + 5,
                  Png.begin() + At + 5 + Size);
    At += 5 + Size;
    ++Blocks;
  }
  CHECK_EQ(Blocks, 3);
  REQUIRE_EQ(Stored.size(), static_cast<size_t>(Height) * (Width * 4 + 1));
  for (uint32_t Row = 0; Row < Height; ++Row) {
    const size_t From = static_cast<size_t>(Row) * (Width * 4 + 1);
    CHECK_EQ(Stored[From], 0);
    CHECK(std::equal(Stored.begin() + From + 1,
                     Stored.begin() + From + 1 + Width * 4,
                     Pixels.begin() + static_cast<size_t>(Row) * Width * 4));
  }
}

TEST_CASE(
    "WritePng - nothing is written for a size that isn't the pixels' "
    "or for a path that can't be") {
  CHECK_FALSE(WritePng(Temp("screenshot_test_c.png"), 0, 5, {}));
  CHECK_FALSE(WritePng(Temp("screenshot_test_c.png"), 2, 2, {1, 2, 3}));
  CHECK_FALSE(WritePng(Temp("no_such_folder_x/y/z.png"), 1, 1, {1, 2, 3, 4}));
}
