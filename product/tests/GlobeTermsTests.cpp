// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <vector>

#include "net/GlobeTerms.h"

TEST_CASE("GlobeTerms - come back as sent, and not from bytes cut short or "
          "padded") {
  const GlobeTerms Sent{4242, 6, 30.5f};
  const std::vector<uint8_t> Wire = EncodeGlobeTerms(Sent);
  const auto Got = DecodeGlobeTerms(Wire);
  REQUIRE(Got.has_value());
  CHECK(*Got == Sent);

  for (size_t Length = 0; Length < Wire.size(); ++Length) {
    CHECK_FALSE(DecodeGlobeTerms(std::vector<uint8_t>(
                                     Wire.begin(), Wire.begin() + Length))
                    .has_value());
  }
  std::vector<uint8_t> Padded = Wire;
  Padded.push_back(0);
  CHECK_FALSE(DecodeGlobeTerms(Padded).has_value());
}
