// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cmath>
#include <string>
#include <vector>

#include "engine/net/ByteStream.h"

TEST_CASE("ByteStream - what is written is read back in the same order") {
  std::vector<uint8_t> Wire{9};
  ByteWriter W(&Wire);
  W.Bits<int32_t>(-5);
  W.Bits(-0.f);
  W.Text(std::string("a\0b", 3));
  W.Bytes({1, 2, 3});
  W.Text("");

  // appended, and read from where it starts
  ByteReader R(Wire, 1);
  CHECK_EQ(R.Bits<int32_t>(), -5);
  CHECK(std::signbit(R.Bits<float>()));
  CHECK_EQ(R.Text(), std::string("a\0b", 3));
  CHECK(R.Bytes() == std::vector<uint8_t>{1, 2, 3});
  CHECK_EQ(R.Text(), "");
  CHECK(R.Ok());
  CHECK_EQ(R.Offset(), Wire.size());
}

TEST_CASE("ByteStream - values are little endian") {
  std::vector<uint8_t> Wire;
  ByteWriter(&Wire).Bits<uint32_t>(0x01020304u);
  CHECK(Wire == std::vector<uint8_t>{4, 3, 2, 1});
}

TEST_CASE("ByteStream - a read past the end fails, and so does every one "
          "after it") {
  const std::vector<uint8_t> Wire{1, 2, 3};
  ByteReader R(Wire);
  CHECK_EQ(R.Bits<uint32_t>(), 0u);
  CHECK_FALSE(R.Ok());
  // there is a byte left, but the reader is out of step with the writer
  CHECK_EQ(R.Bits<uint8_t>(), 0);
  CHECK(R.Text().empty());
  CHECK(R.Bytes().empty());
}

TEST_CASE("ByteStream - a length more than what is left could hold fails") {
  std::vector<uint8_t> Wire;
  ByteWriter W(&Wire);
  W.Count(2);
  W.Bits<uint64_t>(0);
  CHECK_EQ(ByteReader(Wire).Count(4), 2u);
  ByteReader TooLong(Wire);
  CHECK_EQ(TooLong.Count(5), 0u);
  CHECK_FALSE(TooLong.Ok());

  std::vector<uint8_t> Lying;
  ByteWriter(&Lying).Count(0xFFFFFFF0u);
  ByteReader Text(Lying);
  CHECK(Text.Text().empty());
  CHECK_FALSE(Text.Ok());
}
