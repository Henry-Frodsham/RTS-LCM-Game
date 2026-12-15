// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include "TestThreadIds.h"
#include "render/RenderSystem.h"
#include "ui/LineChart.h"
#include "ui/MarketListing.h"
#include "ui/OverlayController.h"
#include "ui/UIBackdrop.h"
#include "ui/UiStyle.h"

using Spans = std::vector<LineSpan>;

TEST_CASE("LineSpans - a rising line climbs a row a column, and a falling "
          "one descends") {
  CHECK(LineSpans({0, 10}, 4, 5) ==
        Spans{{0, 3, 4}, {1, 2, 3}, {2, 1, 2}, {3, 0, 1}});
  CHECK(LineSpans({10, 0}, 4, 5) ==
        Spans{{0, 0, 1}, {1, 1, 2}, {2, 2, 3}, {3, 3, 4}});
}

TEST_CASE("LineSpans - a peak is drawn up to its top and back down") {
  CHECK(LineSpans({0, 10, 0}, 4, 5) ==
        Spans{{0, 2, 4}, {1, 0, 2}, {2, 0, 2}, {3, 2, 4}});
}

TEST_CASE("LineSpans - one value, or all alike, is a line across the middle") {
  const Spans Middle{{0, 2, 2}, {1, 2, 2}, {2, 2, 2}};
  CHECK(LineSpans({7}, 3, 5) == Middle);
  CHECK(LineSpans({4, 4, 4}, 3, 5) == Middle);
  // and a grid one row tall has only the one to draw in
  CHECK(LineSpans({0, 9}, 2, 1) == Spans{{0, 0, 0}, {1, 0, 0}});
}

TEST_CASE("LineSpans - nothing to draw, or nowhere to draw it, is no spans") {
  CHECK(LineSpans({}, 4, 5).empty());
  CHECK(LineSpans({1, 2}, 0, 5).empty());
  CHECK(LineSpans({1, 2}, 4, 0).empty());
}

TEST_CASE("LineSpans - spans stay inside the grid, a column each, whatever "
          "the values, and the same values draw the same line") {
  const std::vector<int32_t> Values{2147483647, -2147483647 - 1, 0, 5, 5, -9};
  const Spans Drawn = LineSpans(Values, 24, 16);
  REQUIRE_EQ(Drawn.size(), 24u);
  for (std::size_t c = 0; c < Drawn.size(); ++c) {
    CHECK_EQ(Drawn[c].Column, c);
    CHECK_LE(Drawn[c].Top, Drawn[c].Bottom);
    CHECK_LT(Drawn[c].Bottom, 16u);
  }
  CHECK(LineSpans(Values, 24, 16) == Drawn);
}

// ------------------------------------------------------------- listing

namespace {
// goods A to D with these nets, in hundredths a minute
MarketReport Market(const std::vector<int32_t>& Nets) {
  MarketReport Report;
  for (std::size_t g = 0; g < Nets.size(); ++g) {
    const std::string Name(1, static_cast<char>('A' + g));
    Report.Goods.push_back({Name, "Good " + Name, 10});
    Report.Supply.push_back(Nets[g] > 0 ? Nets[g] : 0);
    Report.Demand.push_back(Nets[g] < 0 ? -Nets[g] : 0);
  }
  Report.Stock.assign(Nets.size(), 0);
  Report.Prices.assign(Nets.size(), 10);
  return Report;
}
using Goods = std::vector<std::size_t>;
}  // namespace

TEST_CASE("CountGoods - all, those in want and those in surplus, a balanced "
          "good being only the first") {
  const MarketCounts Counts = CountGoods(Market({-300, 0, 150, 200, -1}));
  CHECK_EQ(Counts.All, 5u);
  CHECK_EQ(Counts.Short, 2u);
  CHECK_EQ(Counts.Surplus, 2u);
  CHECK_EQ(CountGoods(MarketReport{}).All, 0u);
  // a good past the end of a count has none of it
  CHECK_EQ(NetOf(Market({100}), 7), 0);
}

TEST_CASE("ListGoods - the filter lets through the goods in want or in "
          "surplus, and none for a market with no goods") {
  const MarketReport Report = Market({-300, 0, 150, 200, -100});
  CHECK(ListGoods(Report, MarketFilter::All, MarketSort::Catalogue, "") ==
        Goods{0, 1, 2, 3, 4});
  CHECK(ListGoods(Report, MarketFilter::Short, MarketSort::Catalogue, "") ==
        Goods{0, 4});
  CHECK(ListGoods(Report, MarketFilter::Surplus, MarketSort::Catalogue,
                  "") == Goods{2, 3});
  CHECK(ListGoods(MarketReport{}, MarketFilter::All, MarketSort::NetUp, "")
            .empty());
}

TEST_CASE("ListGoods - sorted by net, the most in want first or the most in "
          "surplus first, equal nets keeping the catalogue's order") {
  const MarketReport Report = Market({0, -300, 150, 0, -300});
  CHECK(ListGoods(Report, MarketFilter::All, MarketSort::NetUp, "") ==
        Goods{1, 4, 0, 3, 2});
  CHECK(ListGoods(Report, MarketFilter::All, MarketSort::NetDown, "") ==
        Goods{2, 0, 3, 1, 4});
}

TEST_CASE("ListGoods - a search keeps the goods whose names hold it, "
          "whatever the case, along with the filter") {
  MarketReport Report = Market({-100, 100, 100});
  Report.Goods[0].Label = "Iron ore";
  Report.Goods[1].Label = "Ale";
  Report.Goods[2].Label = "Tools";
  CHECK(ListGoods(Report, MarketFilter::All, MarketSort::Catalogue, "OR") ==
        Goods{0});
  CHECK(ListGoods(Report, MarketFilter::All, MarketSort::Catalogue, "o") ==
        Goods{0, 2});
  CHECK(ListGoods(Report, MarketFilter::Surplus, MarketSort::Catalogue,
                  "o") == Goods{2});
  CHECK(ListGoods(Report, MarketFilter::All, MarketSort::Catalogue, "zzz")
            .empty());
  // the whole name, and more than the name, is no match
  CHECK(ListGoods(Report, MarketFilter::All, MarketSort::Catalogue, "ale") ==
        Goods{1});
  CHECK(ListGoods(Report, MarketFilter::All, MarketSort::Catalogue, "alexa")
            .empty());
}

TEST_CASE("NextSort - the catalogue's order, then by net up, then down, and "
          "round again") {
  CHECK_EQ(NextSort(MarketSort::Catalogue), MarketSort::NetUp);
  CHECK_EQ(NextSort(MarketSort::NetUp), MarketSort::NetDown);
  CHECK_EQ(NextSort(MarketSort::NetDown), MarketSort::Catalogue);
}

TEST_CASE("PriceHistory - a price is noted each time prices change, the "
          "last few of them kept") {
  PriceHistory History;
  CHECK(History.Of(0).empty());
  History.Record({5, 50});
  History.Record({5, 50});
  CHECK(History.Of(0) == std::vector<int32_t>{5});
  History.Record({6, 50});
  CHECK(History.Of(0) == std::vector<int32_t>{5, 6});
  CHECK(History.Of(1) == std::vector<int32_t>{50, 50});
  CHECK(History.Of(2).empty());
  for (int32_t Price = 7; Price < 30; ++Price) History.Record({Price, 50});
  const std::vector<int32_t> Last = History.Of(0);
  REQUIRE_EQ(Last.size(), PriceHistory::kLength);
  CHECK_EQ(Last.back(), 29);
  CHECK_EQ(Last.front(), 29 - static_cast<int32_t>(PriceHistory::kLength) + 1);
}

TEST_CASE("PriceHistory - prices for a different number of goods start it "
          "again") {
  PriceHistory History;
  History.Record({1, 2});
  History.Record({1, 3});
  History.Record({1, 2, 3});
  CHECK(History.Of(0) == std::vector<int32_t>{1});
  CHECK(History.Of(2) == std::vector<int32_t>{3});
}

// ------------------------------------------------------------- overlay

TEST_CASE("OverlayController - a line graph is drawn in a panel as strips "
          "of its colour, climbing with its values, and drawn again in "
          "place") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  const OverlayModel& Model = RS.GetOverlayController()->GetModel();
  const int Thread = NextTestThread();
  const std::string Id = std::to_string(Thread);
  const std::string Panel = "TL_window_" + Id;
  const std::string Line = "TL_line_" + Id;
  UIBackdrop Window("TL_window", {0.2f, 0.2f}, {0.5f, 0.5f}, Thread);
  RS.RenderQueue->Enqueue(
      OverlayAddLineEvent(Line, Panel, {0.1f, 0.05f}, {0.2f, 0.1f}));
  // with no size, a name taken, or no panel, there is no line
  RS.RenderQueue->Enqueue(
      OverlayAddLineEvent("TL_flat_" + Id, Panel, {0.1f}, {0.2f, 0.1f}));
  RS.RenderQueue->Enqueue(
      OverlayAddLineEvent(Line, Panel, {0.3f, 0.3f}, {0.1f, 0.1f}));
  RS.RenderQueue->Enqueue(OverlayAddLineEvent("TL_lost_" + Id, "TL_none",
                                              {0.1f, 0.1f}, {0.1f, 0.1f}));
  RS.RenderQueue->Dispatch();
  const UiElement* Graph = Model.Find(Line);
  REQUIRE(Graph != nullptr);
  CHECK_EQ(Graph->Parent, Panel);
  CHECK(Graph->Left == doctest::Approx(0.1f));
  CHECK(Graph->Width == doctest::Approx(0.2f));
  CHECK(Model.Find("TL_flat_" + Id) == nullptr);
  CHECK(Model.Find("TL_lost_" + Id) == nullptr);
  // nothing drawn until it has values
  CHECK(Graph->Children.empty());

  const auto Drawn = [&Model, Graph]() {
    std::vector<const UiElement*> Strips;
    for (const std::string& Name : Graph->Children) {
      const UiElement* Strip = Model.Find(Name);
      CHECK_EQ(Strip->Parent, Graph->Name);
      if (Strip->Visible) Strips.push_back(Strip);
    }
    return Strips;
  };
  RS.RenderQueue->Enqueue(OverlaySetLineEvent(Line, {1, 5, 9}, "#FF0000"));
  // there's no line to draw
  RS.RenderQueue->Enqueue(OverlaySetLineEvent("TL_none", {1, 2}, "#FF0000"));
  RS.RenderQueue->Dispatch();
  std::vector<const UiElement*> Strips = Drawn();
  REQUIRE_GT(Strips.size(), 1u);
  const std::size_t Made = Graph->Children.size();
  for (const UiElement* Strip : Strips) {
    CHECK_EQ(Strip->Material, "#FF0000");
    CHECK_GE(Strip->Left, 0.f);
    CHECK_LE(Strip->Left + Strip->Width, Graph->Width + 0.0001f);
    CHECK_LE(Strip->Top + Strip->Height, Graph->Height + 0.0001f);
  }
  // a rising line starts low and ends high
  CHECK_GT(Strips.front()->Top, Strips.back()->Top);
  CHECK(Model.Find("TL_none") == nullptr);

  // a colour it doesn't know is drawn in the style's fill colour
  RS.RenderQueue->Enqueue(OverlaySetLineEvent(Line, {9, 1}, "NOT_A_COLOUR"));
  RS.RenderQueue->Dispatch();
  Strips = Drawn();
  REQUIRE_FALSE(Strips.empty());
  CHECK_EQ(Strips.front()->Material, UiStyle::Game().ProgressFillColour);
  CHECK_LT(Strips.front()->Top, Strips.back()->Top);
  CHECK_EQ(Graph->Children.size(), Made);

  // no values draws nothing, its strips kept to draw with again
  RS.RenderQueue->Enqueue(OverlaySetLineEvent(Line, {}, "#FF0000"));
  RS.RenderQueue->Dispatch();
  CHECK(Drawn().empty());
  CHECK_EQ(Graph->Children.size(), Made);
  RS.RenderQueue->Enqueue(OverlaySetLineEvent(Line, {3}, "#00FF00"));
  RS.RenderQueue->Dispatch();
  CHECK_EQ(Drawn().size(), Made);
}
