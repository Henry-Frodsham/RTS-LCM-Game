// Copyright (c) 2026 Henry Frodsham
#include "engine/ui/LineChart.h"

#include <algorithm>
#include <cmath>
#include <vector>

namespace {
// the row, as a fraction of a row, that the line crosses at a point T of the
// way along it, T in [0, Values.size() - 1]
double RowAt(const std::vector<int32_t>& Values, double T, int32_t Lowest,
             int32_t Highest, std::size_t Rows) {
  const double Last = static_cast<double>(Rows - 1);
  if (Values.size() < 2 || Lowest == Highest) return Last * 0.5;
  const std::size_t From = std::min(static_cast<std::size_t>(T),
                                    Values.size() - 2);
  const double Along = T - static_cast<double>(From);
  const double Value = Values[From] + (static_cast<double>(Values[From + 1]) -
                                       Values[From]) * Along;
  return (Highest - Value) / (static_cast<double>(Highest) - Lowest) * Last;
}
}  // namespace

std::vector<LineSpan> LineSpans(const std::vector<int32_t>& Values,
                                std::size_t Columns, std::size_t Rows) {
  std::vector<LineSpan> Spans;
  if (Values.empty() || Columns == 0 || Rows == 0) return Spans;
  const auto [Lowest, Highest] =
      std::minmax_element(Values.begin(), Values.end());
  const double Width = static_cast<double>(Values.size() - 1);
  for (std::size_t c = 0; c < Columns; ++c) {
    // the line's height where the column starts and ends
    const double Start = RowAt(Values, Width * static_cast<double>(c) /
                                           static_cast<double>(Columns),
                               *Lowest, *Highest, Rows);
    const double End = RowAt(Values, Width * static_cast<double>(c + 1) /
                                         static_cast<double>(Columns),
                             *Lowest, *Highest, Rows);
    Spans.push_back({c, static_cast<std::size_t>(std::lround(
                            std::min(Start, End))),
                     static_cast<std::size_t>(std::lround(
                         std::max(Start, End)))});
  }
  return Spans;
}
