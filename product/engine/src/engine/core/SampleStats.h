// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

// what a run of measurements came to, for the drive tool's frame and tick
// times (tools/drive.py measure)
struct SampleStats {
  size_t Count = 0;
  double Mean = 0;
  double P50 = 0;
  double P95 = 0;
  double P99 = 0;
  double Max = 0;
};

// the nearest-rank percentile of sorted values, Fraction 0 to 1
inline double PercentileOf(const std::vector<double>& Sorted, double Fraction) {
  if (Sorted.empty()) return 0;
  const auto Rank = static_cast<size_t>(
      std::ceil(Fraction * static_cast<double>(Sorted.size())));
  return Sorted[std::clamp<size_t>(Rank, 1, Sorted.size()) - 1];
}

inline SampleStats Summarise(std::vector<double> Values) {
  SampleStats Stats;
  if (Values.empty()) return Stats;
  std::sort(Values.begin(), Values.end());
  double Sum = 0;
  for (const double Value : Values) Sum += Value;
  Stats.Count = Values.size();
  Stats.Mean = Sum / static_cast<double>(Values.size());
  Stats.P50 = PercentileOf(Values, 0.50);
  Stats.P95 = PercentileOf(Values, 0.95);
  Stats.P99 = PercentileOf(Values, 0.99);
  Stats.Max = Values.back();
  return Stats;
}
