// Copyright (c) 2026 Henry Frodsham
#include "engine/ui/PieChart.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace {
constexpr double kTurn = 6.283185307179586;

int64_t TotalOf(const std::vector<int64_t>& Shares) {
  int64_t Total = 0;
  for (const int64_t Share : Shares) Total += std::max<int64_t>(Share, 0);
  return Total;
}
}  // namespace

int PieSliceAt(const std::vector<int64_t>& Shares, float X, float Y) {
  const int64_t Total = TotalOf(Shares);
  if (Total <= 0 || X * X + Y * Y > 1.f) return -1;
  // clockwise from the top, y being down. + 0.0 makes -0 +0, which atan2
  // would take as straight down
  double Angle = std::atan2(static_cast<double>(X) + 0.0,
                            0.0 - static_cast<double>(Y));
  if (Angle < 0.0) Angle += kTurn;
  const double Target = Angle / kTurn * static_cast<double>(Total);
  int Last = -1;
  int64_t Before = 0;
  for (std::size_t i = 0; i < Shares.size(); ++i) {
    if (Shares[i] <= 0) continue;
    Before += Shares[i];
    Last = static_cast<int>(i);
    if (Target < static_cast<double>(Before)) return Last;
  }
  return Last;
}

std::vector<PieSpan> PieSpans(const std::vector<int64_t>& Shares,
                              std::size_t Rows) {
  std::vector<PieSpan> Spans;
  const int64_t Total = TotalOf(Shares);
  if (Total <= 0 || Rows == 0) return Spans;
  for (std::size_t Row = 0; Row < Rows; ++Row) {
    // the strip's middle, down from the centre in radii
    const double Y = -1.0 + (2.0 * static_cast<double>(Row) + 1.0) /
                                static_cast<double>(Rows);
    const double Half = std::sqrt(std::max(1.0 - Y * Y, 0.0));
    // where the strip meets the circle, the top, and each slice's edge
    std::vector<double> Cuts{-Half, Half};
    if (Y < 0.0) Cuts.push_back(0.0);
    int64_t Before = 0;
    for (const int64_t Share : Shares) {
      Before += std::max<int64_t>(Share, 0);
      const double Angle = kTurn * static_cast<double>(Before) /
                           static_cast<double>(Total);
      const double Down = -std::cos(Angle);
      if (std::abs(Down) < 1e-12) continue;
      const double Along = Y / Down;
      const double X = Along * std::sin(Angle);
      if (Along > 0.0 && std::abs(X) < Half) Cuts.push_back(X);
    }
    std::sort(Cuts.begin(), Cuts.end());
    for (std::size_t c = 0; c + 1 < Cuts.size(); ++c) {
      if (Cuts[c + 1] - Cuts[c] < 1e-9) continue;
      const double Middle = (Cuts[c] + Cuts[c + 1]) * 0.5;
      const int Slice = PieSliceAt(Shares, static_cast<float>(Middle),
                                   static_cast<float>(Y));
      if (Slice < 0) continue;
      const float Left = static_cast<float>((Cuts[c] + 1.0) * 0.5);
      const float Right = static_cast<float>((Cuts[c + 1] + 1.0) * 0.5);
      // one span for a slice the strip only crosses the top of
      if (!Spans.empty() && Spans.back().Row == Row &&
          Spans.back().Slice == static_cast<std::size_t>(Slice)) {
        Spans.back().Right = Right;
      } else {
        Spans.push_back({Row, Left, Right, static_cast<std::size_t>(Slice)});
      }
    }
  }
  return Spans;
}
