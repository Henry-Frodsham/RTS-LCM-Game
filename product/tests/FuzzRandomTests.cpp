// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include "engine/core/FuzzRandom.h"

TEST_CASE("FuzzRandom - a seed gives the same numbers, and another seed "
          "others") {
  FuzzRandom A(42);
  FuzzRandom B(42);
  for (int N = 0; N < 100; ++N) CHECK_EQ(A.Next(), B.Next());
  FuzzRandom C(43);
  FuzzRandom D(42);
  CHECK_NE(C.Next(), D.Next());
}

TEST_CASE("FuzzRandom - Roll stays below its bound and covers it") {
  FuzzRandom Random(1);
  bool Seen[6] = {};
  for (int N = 0; N < 1000; ++N) {
    const uint32_t Rolled = Random.Roll(6);
    REQUIRE_LT(Rolled, 6u);
    Seen[Rolled] = true;
  }
  for (const bool Each : Seen) CHECK(Each);
  CHECK_EQ(Random.Roll(0), 0u);
  CHECK_EQ(Random.Roll(1), 0u);
}
