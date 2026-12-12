// Copyright (c) 2026 Henry Frodsham
#include "ui/CityMarketWindow.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "render/RenderSystem.h"
#include "ui/UiStyle.h"
#include "ui/UiTable.h"

namespace {
// the window's top left and size in the viewport's 0-1 space, centred
// right of the city management tab
constexpr float kWidth = 0.55f;
constexpr float kHeight = 0.6f;
constexpr float kLeft = kWindowsCentreX - kWidth * 0.5f;
constexpr float kTop = 0.5f - kHeight * 0.5f;
// the X's centre, in from the window's top right corner
constexpr float kCloseInsetX = 0.015f;
constexpr float kCloseInsetY = 0.03f;
// the scroll bar down the window's left, and the stock box right of it:
// clear of the window's sides, their tops below the X, to its bottom. the
// box's text clear of the box, as on the city management tab
constexpr float kBoxInsetX = 0.01f;
constexpr float kBoxTop = 0.06f;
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
enum ColumnIndex { kGood, kSupply, kDemand, kPrice, kNet, kStock };
constexpr std::array<Column, 6> kColumns = {{
    {"Good", "_label", 0.f},
    {"Supply", "_supply", 0.27f},
    {"Demand", "_demand", 0.42f},
    {"Price", "_price", 0.57f},
    {"Net", "_net", 0.7f},
    {"Stock", "", 0.85f},
}};
}  // namespace

CityMarketWindow::CityMarketWindow(InputDevice* Device, EventQueue* Inbox,
                                   int ThreadId)
    : Window("city_market_window", {kLeft, kTop}, {kWidth, kHeight},
             ThreadId, "Market", 1),
      CloseButton(
          "city_market_close", "X",
          {kLeft + kWidth - kCloseInsetX, kTop + kCloseInsetY}, Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CloseCityMarketCommand{});
          },
          Inbox, ThreadId),
      Bar("city_market_scroll", {kLeft + kBoxInsetX, kTop + kBoxTop},
          {kBarWidth, kBoxHeight}, ThreadId),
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
  for (const Column& Each : kColumns) Lefts.push_back(kBoxWidth * Each.Left);
  for (std::string& Rule : DrawTableRules(
           {StockName, "city_market_rules", "_" + std::to_string(ThreadId),
            Lefts, kBoxWidth, kBoxHeight, kTextInsetY,
            Style.TextHeight * kRowSpacing, Fit() + 1})) {
    Parts.push_back(std::move(Rule));
  }
  for (std::size_t c = 0; c < kColumns.size(); ++c) {
    const float Left = kBoxWidth * kColumns[c].Left + kTextInsetX;
    const float Right = c + 1 < kColumns.size()
                            ? kBoxWidth * kColumns[c + 1].Left
                            : kBoxWidth - kTextInsetX;
    const std::string Name = std::string("city_market_heading") +
                             kColumns[c].Suffix + "_" +
                             std::to_string(ThreadId);
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        StockName, Name, kColumns[c].Heading, "WHITE", {Left, kTextInsetY},
        {Right - Left - kTextInsetX, Style.TextHeight}));
    Parts.push_back(Name);
  }
  std::vector<std::string> Carried = CloseButton.BoundedNames();
  Carried.push_back(Bar.BoundedNames().front());
  Carried.push_back(StockName);
  Window.Carry(std::move(Carried));
  Show(false);
}

const CityMarketWindow::Line& CityMarketWindow::LineFor(std::size_t Index) {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem& RS = RenderSystem::GetInstance();
  while (Lines.size() <= Index) {
    // below the heading line
    const float Top = kTextInsetY + Style.TextHeight * kRowSpacing *
                                        static_cast<float>(Lines.size() + 1);
    Line Row;
    for (std::size_t c = 0; c < kColumns.size(); ++c) {
      const float Left = kBoxWidth * kColumns[c].Left + kTextInsetX;
      const float Right = c + 1 < kColumns.size()
                              ? kBoxWidth * kColumns[c + 1].Left
                              : kBoxWidth - kTextInsetX;
      Row.push_back("city_market_" + std::to_string(Lines.size()) +
                    kColumns[c].Suffix + "_" + std::to_string(Thread));
      RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
          StockName, Row.back(), "", "WHITE", {Left, Top},
          {Right - Left - kTextInsetX, Style.TextHeight}));
    }
    Lines.push_back(std::move(Row));
    ShowLine(Lines.back(), false);
  }
  return Lines[Index];
}

void CityMarketWindow::ShowMarket(const MarketReport& Report) {
  Market = Report;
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
  const std::size_t Count = Market.Goods.size();
  return Count > Fit() ? static_cast<float>(Count - Fit()) : 0.f;
}

void CityMarketWindow::Refresh() {
  Offset = std::min(Offset, MaxOffset());
  const std::size_t First = FirstShown();
  const std::size_t Rows = std::min(Market.Goods.size(), Fit());
  // a report is the city's whole market, so every count is as long as its
  // goods
  for (std::size_t i = 0; i < Rows; ++i) {
    const std::size_t r = First + i;
    const Line& Row = LineFor(i);
    const auto At = [r](const ResourceCounts& Counts) {
      return r < Counts.size() ? Counts[r] : 0;
    };
    SetText(Row[kGood], Market.Goods[r].Label);
    SetText(Row[kSupply], HundredthsText(At(Market.Supply)));
    SetText(Row[kDemand], HundredthsText(At(Market.Demand)));
    SetText(Row[kPrice], std::to_string(At(Market.Prices)));
    const int64_t Net = int64_t{At(Market.Supply)} - At(Market.Demand);
    SetText(Row[kNet], (Net > 0 ? "+" : "") + HundredthsText(Net),
            SignColour(Net));
    SetText(Row[kStock], std::to_string(At(Market.Stock)));
  }
  Bar.Show(First, Rows, Market.Goods.size());
  const std::size_t Before = Used;
  Used = Rows;
  for (std::size_t i = 0; i < Lines.size(); ++i) {
    // only lines that came or went change
    if ((i < Used) != (i < Before)) ShowLine(Lines[i], Shown && i < Used);
  }
}

void CityMarketWindow::ShowLine(const Line& Row, bool Visible) const {
  RenderSystem& RS = RenderSystem::GetInstance();
  for (const std::string& Cell : Row) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, Cell, Visible));
  }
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
  RenderSystem& RS = RenderSystem::GetInstance();
  for (const std::string& Part : Parts) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, Part, Visible));
  }
  for (std::size_t i = 0; i < Used; ++i) {
    ShowLine(Lines[i], Visible);
  }
  Shown = Visible;
}
