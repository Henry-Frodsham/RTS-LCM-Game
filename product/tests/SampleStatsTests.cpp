// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <vector>

#include "engine/core/SampleStats.h"

TEST_CASE("SampleStats - nothing summarises to zeroes") {
  const SampleStats Stats = Summarise({});
  CHECK_EQ(Stats.Count, 0u);
  CHECK_EQ(Stats.Mean, 0.0);
  CHECK_EQ(Stats.Max, 0.0);
}

TEST_CASE("SampleStats - one value is every percentile") {
  const SampleStats Stats = Summarise({4.0});
  CHECK_EQ(Stats.Mean, 4.0);
  CHECK_EQ(Stats.P50, 4.0);
  CHECK_EQ(Stats.P99, 4.0);
  CHECK_EQ(Stats.Max, 4.0);
}

TEST_CASE("SampleStats - percentiles are nearest rank, in any input order") {
  std::vector<double> Values;
  for (int Each = 100; Each >= 1; --Each) Values.push_back(Each);
  const SampleStats Stats = Summarise(Values);
  CHECK_EQ(Stats.Count, 100u);
  CHECK_EQ(Stats.Mean, doctest::Approx(50.5));
  CHECK_EQ(Stats.P50, 50.0);
  CHECK_EQ(Stats.P95, 95.0);
  CHECK_EQ(Stats.P99, 99.0);
  CHECK_EQ(Stats.Max, 100.0);
}

TEST_CASE("SampleStats - a percentile of nothing is zero") {
  CHECK_EQ(PercentileOf({}, 0.5), 0.0);
  CHECK_EQ(PercentileOf({1.0, 2.0}, 0.0), 1.0);
  CHECK_EQ(PercentileOf({1.0, 2.0}, 1.0), 2.0);
}
