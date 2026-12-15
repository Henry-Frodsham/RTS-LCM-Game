// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// a line graph's geometry: Values joined by straight lines, left to right, the
// lowest at the bottom and the highest at the top. a graph with one value, or
// all alike, is a line across its middle, and one with none draws nothing

// the line drawn on a grid of Columns across and Rows down, one span a column:
// the rows it covers there, Top to Bottom, 0 at the top. a span always covers
// a row, and a steep line covers every row it climbs through in a column
struct LineSpan {
  std::size_t Column;
  std::size_t Top;
  std::size_t Bottom;
  bool operator==(const LineSpan&) const = default;
};
std::vector<LineSpan> LineSpans(const std::vector<int32_t>& Values,
                                std::size_t Columns, std::size_t Rows);
