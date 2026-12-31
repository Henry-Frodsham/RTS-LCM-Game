// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <cstdint>
#include <vector>

// a pie chart's geometry: slices in proportion to Shares (any below none
// count as none), clockwise from the top in their order

// the slice at X across and Y down from the circle's centre, in its radii,
// or -1 outside the circle or with no shares at all
int PieSliceAt(const std::vector<int64_t>& Shares, float X, float Y);

// the pie drawn as Rows strips down its square, each cut where it crosses
// from one slice to the next: a span of Row from Left to Right, as shares
// of the square's width, in Slice
struct PieSpan {
  std::size_t Row;
  float Left;
  float Right;
  std::size_t Slice;
};
std::vector<PieSpan> PieSpans(const std::vector<int64_t>& Shares,
                              std::size_t Rows);
