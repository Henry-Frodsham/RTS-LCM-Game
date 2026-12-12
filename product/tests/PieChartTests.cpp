// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <vector>

#include "sim/InstanceInboxEvent.h"
#include "ui/BuildingManageWindow.h"
#include "ui/PieChart.h"
#include "ui/UiStyle.h"

TEST_CASE("PieSliceAt - slices go clockwise from the top in proportion") {
  // a quarter then three quarters
  const std::vector<int64_t> Shares{1, 3};
  CHECK_EQ(PieSliceAt(Shares, 0.3f, -0.6f), 0);  // just right of the top
  CHECK_EQ(PieSliceAt(Shares, 0.6f, -0.1f), 0);  // just above the right
  CHECK_EQ(PieSliceAt(Shares, 0.6f, 0.1f), 1);   // just below the right
  CHECK_EQ(PieSliceAt(Shares, -0.3f, -0.6f), 1);  // just left of the top
  CHECK_EQ(PieSliceAt(Shares, 0.f, 0.f), 0);      // the centre is the first
}

TEST_CASE("PieSliceAt - nothing outside the circle or with no shares, and "
          "shares of none or below are left out") {
  CHECK_EQ(PieSliceAt({1, 1}, 0.8f, 0.8f), -1);
  CHECK_EQ(PieSliceAt({}, 0.f, 0.f), -1);
  CHECK_EQ(PieSliceAt({0, -4}, 0.1f, 0.1f), -1);
  // the middle one takes nothing: the right half is the first, the left the
  // last
  CHECK_EQ(PieSliceAt({2, 0, -3, 2}, 0.5f, 0.f), 0);
  CHECK_EQ(PieSliceAt({2, 0, -3, 2}, -0.5f, 0.f), 3);
  // a single share is the whole circle
  CHECK_EQ(PieSliceAt({7}, -0.7f, 0.7f), 0);
}

TEST_CASE("PieSpans - strips fill the circle, each span in the slice under "
          "it") {
  const std::vector<int64_t> Shares{1, 2, 3};
  constexpr std::size_t kRows = 40;
  const std::vector<PieSpan> Spans = PieSpans(Shares, kRows);
  REQUIRE_FALSE(Spans.empty());
  std::vector<float> Covered(kRows, 0.f);
  for (const PieSpan& Span : Spans) {
    REQUIRE_LT(Span.Row, kRows);
    CHECK_LT(Span.Left, Span.Right);
    CHECK_GE(Span.Left, 0.f);
    CHECK_LE(Span.Right, 1.f);
    const float Y = -1.f + (2.f * Span.Row + 1.f) / kRows;
    const float Middle = Span.Left + Span.Right - 1.f;
    CHECK_EQ(PieSliceAt(Shares, Middle, Y), static_cast<int>(Span.Slice));
    Covered[Span.Row] += Span.Right - Span.Left;
  }
  // each strip spans the circle's chord at its middle
  for (std::size_t Row = 0; Row < kRows; ++Row) {
    const float Y = -1.f + (2.f * Row + 1.f) / kRows;
    CHECK(Covered[Row] ==
          doctest::Approx(std::sqrt(1.f - Y * Y)).epsilon(1e-4));
  }
  // every slice is drawn
  for (std::size_t Slice = 0; Slice < Shares.size(); ++Slice) {
    bool Drawn = false;
    for (const PieSpan& Span : Spans) Drawn = Drawn || Span.Slice == Slice;
    CHECK(Drawn);
  }
}

TEST_CASE("PieSpans - one whole slice is one span a strip, and nothing is "
          "drawn with no shares or no strips") {
  const std::vector<PieSpan> Whole = PieSpans({5}, 8);
  CHECK_EQ(Whole.size(), 8);
  for (const PieSpan& Span : Whole) CHECK_EQ(Span.Slice, 0);
  CHECK(PieSpans({}, 8).empty());
  CHECK(PieSpans({0, -1}, 8).empty());
  CHECK(PieSpans({1, 1}, 0).empty());
  // the same shares cut the same way each time
  const std::vector<PieSpan> Once = PieSpans({3, 1, 4}, 16);
  const std::vector<PieSpan> Again = PieSpans({3, 1, 4}, 16);
  REQUIRE_EQ(Once.size(), Again.size());
  for (std::size_t s = 0; s < Once.size(); ++s) {
    CHECK_EQ(Once[s].Slice, Again[s].Slice);
    CHECK(Once[s].Left == Again[s].Left);
  }
}

TEST_CASE("OwnershipSlices - a slice for each holder, labelled with its "
          "share, in the chart colours in turn") {
  BuildingReport Mill{"Mill", 1, 4, 4, "mill"};
  Mill.Owners = {{"State", 2}, {"Nobles of Sargot", 1}, {"Workers", 0},
                 {"Wealthy of Sargot", 1}};
  const std::vector<PieSlice> Slices = OwnershipSlices(Mill);
  REQUIRE_EQ(Slices.size(), 3);
  CHECK_EQ(Slices[0].Label, "State (50%)");
  CHECK_EQ(Slices[1].Label, "Nobles of Sargot (25%)");
  CHECK_EQ(Slices[2].Label, "Wealthy of Sargot (25%)");
  CHECK_EQ(Slices[0].Share, 2);
  for (std::size_t i = 0; i < Slices.size(); ++i) {
    CHECK_EQ(Slices[i].Colour, UiStyle::Game().ChartColour(i));
  }
  // a third is rounded
  Mill.Owners = {{"State", 1}, {"Nobles of Sargot", 2}};
  CHECK_EQ(OwnershipSlices(Mill)[0].Label, "State (33%)");
  CHECK_EQ(OwnershipSlices(Mill)[1].Label, "Nobles of Sargot (67%)");
  // no owners, or none who paid, make no pie
  Mill.Owners = {};
  CHECK(OwnershipSlices(Mill).empty());
  Mill.Owners = {{"State", 0}};
  CHECK(OwnershipSlices(Mill).empty());
}
