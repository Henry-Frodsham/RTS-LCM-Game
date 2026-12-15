// Copyright (c) 2026 Henry Frodsham
#include "ui/CityMarketWindow.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "render/RenderSystem.h"
#include "ui/UiStyle.h"
#include "ui/UiTable.h"

namespace {
// the window's top left and size in the viewport's 0-1 space, centred
// right of the city management tab
constexpr float kWidth = 0.65f;
constexpr float kHeight = 0.6f;
constexpr float kLeft = kWindowsCentreX - kWidth * 0.5f;
constexpr float kTop = 0.5f - kHeight * 0.5f;
// the X's centre, in from the window's top right corner
constexpr float kCloseInsetX = 0.015f;
constexpr float kCloseInsetY = 0.03f;
// the controls' strip under the title: its top, and its height, which the
// chips and the search box are centred in
constexpr float kControlsTop = 0.06f;
constexpr float kControlsHeight = 0.045f;
// where across the window each chip starts, and the least each is wide, so
// their captions' lengths never run one into the next
constexpr std::array<float, 3> kChipLefts = {0.01f, 0.115f, 0.22f};
constexpr float kChipWidth = 0.09f;
// the search box: as wide as this, ending as far in from the window's right
// as the table does, with its label to its left
constexpr float kSearchWidth = 0.14f;
constexpr float kSearchLabelWidth = 0.07f;
// the scroll bar down the window's left, and the stock box right of it:
// clear of the window's sides, their tops below the controls, to its bottom.
// the box's text clear of the box, as on the city management tab
constexpr float kBoxInsetX = 0.01f;
constexpr float kBoxTop = kControlsTop + kControlsHeight;
constexpr float kBoxHeight = kHeight - kBoxTop - kBoxInsetX;
constexpr float kBarWidth = 0.012f;
constexpr float kBoxLeft = kBoxInsetX + kBarWidth + kBoxInsetX;
constexpr float kBoxWidth = kWidth - kBoxLeft - kBoxInsetX;
constexpr float kTextInsetX = 0.008f;
constexpr float kTextInsetY = 0.012f;
// a line's height, in text heights
constexpr float kRowSpacing = 1.3f;
// each column: its heading, the name its figures go by, and where across
// the box, in the order they are drawn
struct Column {
  const char* Heading;
  const char* Suffix;
  float Left;
};
enum ColumnIndex { kGood, kPrice, kTrend, kNet, kStock };
constexpr std::array<Column, CityMarketWindow::kColumns> kTable = {{
    {"Good", "_label", 0.f},
    {"Price", "_price", 0.22f},
    {"Trend", "_trend", 0.36f},
    {"Net", "_net", 0.6f},
    {"Stock", "_stock", 0.75f},
}};
// where across the box the OVERVIEW buttons' column starts
constexpr float kButtonsLeft = 0.86f;

// where column c's text starts across the box, and where it ends
float CellLeft(std::size_t c) {
  return kBoxWidth * kTable[c].Left + kTextInsetX;
}
float CellRight(std::size_t c) {
  return kBoxWidth *
         (c + 1 < kTable.size() ? kTable[c + 1].Left : kButtonsLeft);
}

// a chip's caption: what it filters, and how many goods it lets through
std::string ChipCaption(std::size_t Chip, const MarketCounts& Counts) {
  constexpr std::array<const char*, 3> kNames = {"All", "Short", "Surplus"};
  const std::size_t Count[] = {Counts.All, Counts.Short, Counts.Surplus};
  return std::string(kNames[Chip]) + " " + std::to_string(Count[Chip]);
}

// the sort heading's caption: its arrow up for the most in want first
std::string SortCaption(MarketSort Sort) {
  return Sort == MarketSort::NetUp     ? "NET ^"
         : Sort == MarketSort::NetDown ? "NET v"
                                       : "NET";
}

// a press, queued as a command for the instance to answer
template <typename Command>
std::function<void(EventQueue&, float, float)> Sends(Command Press) {
  return [Press](EventQueue& Queue, float, float) { Queue.Enqueue(Press); };
}
}  // namespace

CityMarketWindow::CityMarketWindow(InputDevice* Device, EventQueue* Inbox,
                                   int ThreadId)
    : Device(Device),
      Inbox(Inbox),
      Window("city_market_window", {kLeft, kTop}, {kWidth, kHeight},
             ThreadId, "Market", 1),
      CloseButton(
          "city_market_close", "X",
          {kLeft + kWidth - kCloseInsetX, kTop + kCloseInsetY}, Device,
          Sends(CloseCityMarketCommand{}), Inbox, ThreadId),
      Bar("city_market_scroll", {kLeft + kBoxInsetX, kTop + kBoxTop},
          {kBarWidth, kBoxHeight}, ThreadId),
      Viewing(Device, Inbox, ThreadId),
      OverlayName("UI_Overlay_" + std::to_string(ThreadId)),
      StockName("city_market_stock_" + std::to_string(ThreadId)),
      Thread(ThreadId) {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kBoxLeft, kTop + kBoxTop}, {kBoxWidth, kBoxHeight}, StockName,
      Style.GroupColour(0), OverlayName, true));
  Parts.push_back(StockName);
  // a rule under every line that fits, drawn before the text so the
  // heading band is behind it
  std::vector<float> Lefts;
  for (const Column& Each : kTable) Lefts.push_back(kBoxWidth * Each.Left);
  Lefts.push_back(kBoxWidth * kButtonsLeft);
  for (std::string& Rule : DrawTableRules(
           {StockName, "city_market_rules", "_" + std::to_string(ThreadId),
            Lefts, kBoxWidth, kBoxHeight, kTextInsetY,
            Style.TextHeight * kRowSpacing, Fit() + 1})) {
    Parts.push_back(std::move(Rule));
  }
  for (std::size_t c = 0; c < kTable.size(); ++c) {
    // the sort button stands in the net's heading
    if (c == kNet) continue;
    const float Left = CellLeft(c);
    const float Right = CellRight(c);
    const std::string Name = std::string("city_market_heading") +
                             kTable[c].Suffix + "_" +
                             std::to_string(ThreadId);
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        StockName, Name, kTable[c].Heading, "WHITE", {Left, kTextInsetY},
        {Right - Left - kTextInsetX, Style.TextHeight}));
    Parts.push_back(Name);
  }

  // the controls, centred down their strip
  const float ControlsMiddle = kTop + kControlsTop + kControlsHeight * 0.5f;
  std::vector<std::string> Carried = CloseButton.BoundedNames();
  for (std::size_t c = 0; c < Chips.size(); ++c) {
    Chips[c] = std::make_unique<GenericButton>(
        "city_market_chip_" + std::to_string(c), "",
        std::vector<float>{kLeft + kChipLefts[c], ControlsMiddle}, Device,
        Sends(CityMarketFilterPressedCommand{static_cast<MarketFilter>(c)}),
        Inbox, ThreadId, 0.f, -1.f, 0, kChipWidth);
    Carried.push_back(Chips[c]->BoundedNames().front());
  }
  const float SearchLeft = kLeft + kWidth - kBoxInsetX - kSearchWidth;
  const std::string LabelName =
      "city_market_search_label_" + std::to_string(ThreadId);
  RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
      Window.BoundedNames().front(), LabelName, "Search", "WHITE",
      {SearchLeft - kLeft - kSearchLabelWidth,
       ControlsMiddle - kTop - Style.TextHeight * 0.5f},
      {kSearchLabelWidth, Style.TextHeight}));
  Parts.push_back(LabelName);
  SearchBox = std::make_unique<UITextEntry>(
      "city_market_search",
      std::vector<float>{SearchLeft, ControlsMiddle - Style.TextHeight * 0.5f},
      kSearchWidth, Device,
      [](EventQueue& Queue, const std::string& Text) {
        Queue.Enqueue(CityMarketSearchCommand{Text});
      },
      Inbox, ThreadId, "", 16);
  Carried.push_back(SearchBox->BoundedNames().front());
  // at the net heading's start, in the heading line
  SortButton = std::make_unique<GenericButton>(
      "city_market_sort", SortCaption(Sorting),
      std::vector<float>{kLeft + kBoxLeft + kBoxWidth * kTable[kNet].Left +
                             kTextInsetX * 0.5f,
                         kTop + kBoxTop + kTextInsetY +
                             Style.TextHeight * 0.5f},
      Device, Sends(CityMarketSortPressedCommand{}), Inbox, ThreadId, 0.f,
      Style.TextHeight * (kRowSpacing - 1.f) * 0.25f);
  Carried.push_back(SortButton->BoundedNames().front());
  Carried.push_back(Bar.BoundedNames().front());
  Carried.push_back(StockName);
  Window.Carry(std::move(Carried));
  ShowControls();
  Show(false);
}

const CityMarketWindow::Line& CityMarketWindow::LineFor(std::size_t Index) {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem& RS = RenderSystem::GetInstance();
  while (Lines.size() <= Index) {
    // below the heading line
    const float Top = kTextInsetY + Style.TextHeight * kRowSpacing *
                                        static_cast<float>(Lines.size() + 1);
    const std::size_t At = Lines.size();
    Line Row;
    for (std::size_t c = 0; c < kTable.size(); ++c) {
      Row.Cells[c] = "city_market_" + std::to_string(At) + kTable[c].Suffix +
                     "_" + std::to_string(Thread);
      if (c == kTrend) {
        // a graph the height of the text, clear of the cell's edges
        RS.RenderQueue->Enqueue(OverlayAddLineEvent(
            Row.Cells[c], StockName,
            {CellLeft(c), Top + Style.TextHeight * 0.1f},
            {CellRight(c) - CellLeft(c) - kTextInsetX * 2.f,
             Style.TextHeight * 0.8f}));
        continue;
      }
      RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
          StockName, Row.Cells[c], "", "WHITE", {CellLeft(c), Top},
          {CellRight(c) - CellLeft(c) - kTextInsetX, Style.TextHeight}));
    }
    // at the box's right, centred on its line with a quarter of the
    // line's spare height clear above and below
    Row.Button = std::make_unique<GenericButton>(
        "city_market_overview_" + std::to_string(At), "OVERVIEW",
        std::vector<float>{kLeft + kBoxLeft + kBoxWidth - kTextInsetX,
                           kTop + kBoxTop + Top + Style.TextHeight * 0.5f},
        Device,
        [At](EventQueue& Queue, float, float) {
          Queue.Enqueue(CityMarketOverviewPressedCommand{At});
        },
        Inbox, Thread, 1.f,
        Style.TextHeight * (kRowSpacing - 1.f) * 0.25f);
    Window.Carry(Row.Button->BoundedNames());
    Lines.push_back(std::move(Row));
    ShowLine(Lines.back(), false);
  }
  return Lines[Index];
}

void CityMarketWindow::Overview(std::size_t Slot) {
  const std::size_t At = FirstShown() + Slot;
  if (Slot >= Used || At >= Listed.size()) return;
  const std::size_t Good = Listed[At];
  Viewed = Good;
  Viewing.Open(Market.Goods[Good].Label, SourceSlices(Market, Good),
               StockText(Market, Good));
}

void CityMarketWindow::ShowMarket(const MarketReport& Report) {
  Market = Report;
  Prices.Record(Market.Prices);
  if (Viewing.IsOpen()) {
    if (Viewed < Market.Goods.size()) {
      Viewing.Update(SourceSlices(Market, Viewed),
                     StockText(Market, Viewed));
    } else {
      Viewing.Close();
    }
  }
  Refresh();
}

void CityMarketWindow::SetFilter(MarketFilter Filter) {
  Filtering = Filter;
  Offset = 0.f;
  Refresh();
}

void CityMarketWindow::SetSearch(const std::string& Search) {
  Searching = Search;
  Offset = 0.f;
  Refresh();
}

void CityMarketWindow::StepSort() {
  Sorting = NextSort(Sorting);
  Offset = 0.f;
  Refresh();
}

void CityMarketWindow::Scroll(float Notches) {
  const std::size_t Before = FirstShown();
  Offset = std::clamp(Offset - Notches, 0.f, MaxOffset());
  if (FirstShown() != Before) Refresh();
}

std::size_t CityMarketWindow::Fit() {
  // the heading takes the box's first line
  return UiStyle::Game().LinesIn(kBoxHeight, kRowSpacing, kTextInsetY) -
         1;
}

float CityMarketWindow::MaxOffset() const {
  const std::size_t Count = Listed.size();
  return Count > Fit() ? static_cast<float>(Count - Fit()) : 0.f;
}

void CityMarketWindow::ShowControls() {
  const MarketCounts Counts = CountGoods(Market);
  for (std::size_t c = 0; c < Chips.size(); ++c) {
    const std::string Caption = ChipCaption(c, Counts);
    if (Caption != ChipText[c]) {
      ChipText[c] = Caption;
      Chips[c]->SetText(Caption);
    }
    Chips[c]->SetColour(c == static_cast<std::size_t>(Filtering)
                            ? UiStyle::Game().ChartColour(0)
                            : UiStyle::Game().ButtonColour);
  }
  if (SortText != SortCaption(Sorting)) {
    SortText = SortCaption(Sorting);
    SortButton->SetText(SortText);
  }
}

void CityMarketWindow::Refresh() {
  Listed = ListGoods(Market, Filtering, Sorting, Searching);
  ShowControls();
  Offset = std::min(Offset, MaxOffset());
  const std::size_t First = FirstShown();
  const std::size_t Rows = std::min(Listed.size(), Fit());
  // a report is the city's whole market, so every count is as long as its
  // goods
  for (std::size_t i = 0; i < Rows; ++i) {
    const std::size_t r = Listed[First + i];
    const Line& Row = LineFor(i);
    const auto At = [r](const ResourceCounts& Counts) {
      return r < Counts.size() ? Counts[r] : 0;
    };
    SetText(Row.Cells[kGood], Market.Goods[r].Label);
    SetText(Row.Cells[kPrice], std::to_string(At(Market.Prices)));
    SetText(Row.Cells[kStock], std::to_string(At(Market.Stock)));
    const int64_t Net = NetOf(Market, r);
    SetText(Row.Cells[kNet], (Net > 0 ? "+" : "") + HundredthsText(Net),
            SignColour(Net));
    // only a graph whose line changed is drawn again
    Line& Drawn = Lines[i];
    std::vector<int32_t> Trend = Prices.Of(r);
    const std::string Colour = SignColour(Net);
    if (Trend != Drawn.Trend || Colour != Drawn.TrendColour) {
      RenderSystem::GetInstance().RenderQueue->Enqueue(
          OverlaySetLineEvent(Row.Cells[kTrend], Trend, Colour));
      Drawn.Trend = std::move(Trend);
      Drawn.TrendColour = Colour;
    }
  }
  Bar.Show(First, Rows, Listed.size());
  const std::size_t Before = Used;
  Used = Rows;
  for (std::size_t i = 0; i < Lines.size(); ++i) {
    // only lines that came or went change
    if ((i < Used) != (i < Before)) ShowLine(Lines[i], Shown && i < Used);
  }
}

void CityMarketWindow::ShowLine(const Line& Row, bool Visible) const {
  RenderSystem& RS = RenderSystem::GetInstance();
  for (const std::string& Cell : Row.Cells) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, Cell, Visible));
  }
  Row.Button->ChangeVisibility(Visible);
}

void CityMarketWindow::SetText(const std::string& Name,
                               const std::string& Text,
                               const std::string& Colour) const {
  OverlayEditTextEvent Edit(Name, OverlayName, {-1.f, -1.f}, {-1.f, -1.f},
                            "USE_OLD", Text);
  Edit.NewTextColour = Colour;
  RenderSystem::GetInstance().RenderQueue->Enqueue(std::move(Edit));
}

void CityMarketWindow::Show(bool Visible) {
  Window.ChangeVisibility(Visible);
  CloseButton.ChangeVisibility(Visible);
  Bar.ChangeVisibility(Visible);
  for (const auto& Chip : Chips) Chip->ChangeVisibility(Visible);
  SortButton->ChangeVisibility(Visible);
  SearchBox->ChangeVisibility(Visible);
  RenderSystem& RS = RenderSystem::GetInstance();
  for (const std::string& Part : Parts) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, Part, Visible));
  }
  for (std::size_t i = 0; i < Used; ++i) {
    ShowLine(Lines[i], Visible);
  }
  if (!Visible) Viewing.Close();
  Shown = Visible;
}
