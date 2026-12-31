// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <bit>
#include <cmath>
#include <cstdint>
#include <limits>

#include "engine/core/DetMath.h"

namespace {
constexpr double kTolerance = 2e-11;
constexpr double kPi = DetMath::kPi;
}  // namespace

TEST_CASE("DetMath - agrees with the standard library to within 2e-11") {
  for (int i = -2000; i <= 2000; ++i) {
    const double X = i / 200.0;
    CHECK(std::fabs(DetMath::Atan(X) - std::atan(X)) < kTolerance);
    // a Y for every quadrant, from a fixed walk rather than a random one
    const double Y = ((i * 7919) % 1000) / 250.0 - 2.0;
    CHECK(std::fabs(DetMath::Atan2(Y, X) - std::atan2(Y, X)) < kTolerance);
  }
  for (int i = -1000; i <= 1000; ++i) {
    const double X = i / 1000.0;
    CHECK(std::fabs(DetMath::Asin(X) - std::asin(X)) < kTolerance);
    CHECK(std::fabs(DetMath::Acos(X) - std::acos(X)) < kTolerance);
  }
}

// these bits were worked out independently (the same steps in Python, whose
// floats are IEEE doubles). a platform that rounds any step differently
// gets other bits, which is what would desync a lockstep match
TEST_CASE("DetMath - gives the same bits on every platform") {
  CHECK_EQ(std::bit_cast<uint64_t>(DetMath::Atan(0.5)),
           0x3fddac670561bb4eull);
  CHECK_EQ(std::bit_cast<uint64_t>(DetMath::Atan2(0.7, -0.2)),
           0x3ffd95e5ac230aebull);
  CHECK_EQ(std::bit_cast<uint64_t>(DetMath::Asin(0.3)),
           0x3fd380159e1516beull);
  CHECK_EQ(std::bit_cast<uint64_t>(DetMath::Acos(-0.45)),
           0x40004ced21730106ull);
  CHECK_EQ(std::bit_cast<uint32_t>(DetMath::Atan2(0.7f, -0.2f)), 0x3fecaf2du);
  CHECK_EQ(std::bit_cast<uint32_t>(DetMath::Asin(0.3f)), 0x3e9c00adu);
}

TEST_CASE("DetMath - the axes, the ends of the range and the origin") {
  CHECK_EQ(DetMath::Atan2(0.0, 0.0), 0.0);
  CHECK_EQ(DetMath::Atan2(0.0, 1.0), 0.0);
  CHECK_EQ(DetMath::Atan2(1.0, 0.0), kPi / 2.0);
  CHECK_EQ(DetMath::Atan2(-1.0, 0.0), -kPi / 2.0);
  CHECK_EQ(DetMath::Atan2(0.0, -1.0), kPi);
  CHECK(DetMath::Atan2(-1e-300, -1.0) == doctest::Approx(-kPi));

  CHECK_EQ(DetMath::Asin(1.0), kPi / 2.0);
  CHECK_EQ(DetMath::Asin(-1.0), -kPi / 2.0);
  CHECK_EQ(DetMath::Asin(0.0), 0.0);
  CHECK_EQ(DetMath::Acos(1.0), 0.0);
  CHECK_EQ(DetMath::Acos(-1.0), kPi);
  CHECK_EQ(DetMath::Acos(0.0), kPi / 2.0);

  const double Inf = std::numeric_limits<double>::infinity();
  CHECK_EQ(DetMath::Atan(Inf), kPi / 2.0);
  CHECK_EQ(DetMath::Atan(-Inf), -kPi / 2.0);
}

TEST_CASE("DetMath - NaN out of range and NaN in, as the standard library") {
  const double NaN = std::numeric_limits<double>::quiet_NaN();
  CHECK(std::isnan(DetMath::Asin(1.0000001)));
  CHECK(std::isnan(DetMath::Asin(-2.0)));
  CHECK(std::isnan(DetMath::Acos(1.5)));
  CHECK(std::isnan(DetMath::Asin(NaN)));
  CHECK(std::isnan(DetMath::Atan(NaN)));
  CHECK(std::isnan(DetMath::Atan2(NaN, 1.0)));
  CHECK(std::isnan(DetMath::Atan2(1.0, NaN)));
}
