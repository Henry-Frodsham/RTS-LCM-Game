// Copyright (c) 2026 Henry Frodsham
#include "ui/CityMarketWindow.h"

#include <array>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "render/RenderSystem.h"
#include "ui/UiStyle.h"

namespace {
// the window's top left and size, centred in the viewport's 0-1 space
constexpr float kWidth = 0.55f;
constexpr float kHeight = 0.6f;
constexpr float kLeft = 0.5f - kWidth * 0.5f;
constexpr float kTop = 0.5f - kHeight * 0.5f;
// the X's centre, in from the window's top right corner
constexpr float kCloseInsetX = 0.015f;
constexpr float kCloseInsetY = 0.03f;
// the stock box: clear of the window's sides, its top below the X, to its
// bottom. its text clear of the box, as on the city management tab
constexpr float kBoxInsetX = 0.01f;
constexpr float kBoxTop = 0.06f;
constexpr float kBoxWidth = kWidth - 2.f * kBoxInsetX;
constexpr float kTextInsetX = 0.008f;
constexpr float kTextInsetY = 0.012f;
// a line's height, in text heights
constexpr float kRowSpacing = 1.3f;
// each column: its heading, the name its figures go by, and where across
// the box it starts. the label column comes first, the rest in
// FigureNames' order
struct Column {
  const char* Heading;
  const char* Suffix;
  float Left;
};
constexpr std::array<Column, 6> kColumns = {{
    {"Good", "_label", 0.f},
    {"Stock", "", 0.25f},
    {"Supply", "_supply", 0.38f},
    {"Demand", "_demand", 0.53f},
    {"Net", "_net", 0.68f},
    {"Price", "_price", 0.83f},
}};
// a good's net in green while more is made than wanted, red while less
constexpr const char* kGainColour = "#6FCF6F";
constexpr const char* kLossColour = "#E06060";

// hundredths a minute as a number to two places, "1.05", "-0.40"
std::string PerMinute(int64_t Hundredths) {
  const int64_t Whole = Hundredths < 0 ? -Hundredths : Hundredths;
  const std::string Cents = std::to_string(Whole % 100);
  return (Hundredths < 0 ? "-" : "") + std::to_string(Whole / 100) + "." +
         (Cents.size() < 2 ? "0" : "") + Cents;
}
}  // namespace

CityMarketWindow::CityMarketWindow(InputDevice* Device, EventQueue* Inbox,
                                   int ThreadId)
    : Window("city_market_window", {kLeft, kTop}, {kWidth, kHeight},
             ThreadId),
      CloseButton(
          "city_market_close", "X",
          {kLeft + kWidth - kCloseInsetX, kTop + kCloseInsetY}, Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CloseCityMarketCommand{});
          },
          Inbox, ThreadId),
      OverlayName("UI_Overlay_" + std::to_string(ThreadId)),
      StockName("city_market_stock_" + std::to_string(ThreadId)),
      Thread(ThreadId) {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kBoxInsetX, kTop + kBoxTop},
      {kBoxWidth, kHeight - kBoxTop - kBoxInsetX}, StockName,
      Style.GroupColour(0), OverlayName, true));
  Parts.push_back(StockName);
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
  Show(false);
}

const CityMarketWindow::Line& CityMarketWindow::LineFor(
    std::size_t Index, const std::string& Key) {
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
      Row.push_back("city_market_" + Key + kColumns[c].Suffix + "_" +
                    std::to_string(Thread));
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
  // a report is the city's whole market, so every count is as long as its
  // goods. lines are named by the good they were added for; every city
  // takes its goods from the one catalogue, so they stay in step
  const std::size_t Count = Report.Goods.size();
  for (std::size_t r = 0; r < Count; ++r) {
    const Line& Row = LineFor(r, Report.Goods[r].Key);
    const auto At = [r](const ResourceCounts& Counts) {
      return r < Counts.size() ? Counts[r] : 0;
    };
    SetText(Row[0], Report.Goods[r].Label);
    SetText(Row[1], std::to_string(At(Report.Stock)));
    SetText(Row[2], PerMinute(At(Report.Supply)));
    SetText(Row[3], PerMinute(At(Report.Demand)));
    const int64_t Net = int64_t{At(Report.Supply)} - At(Report.Demand);
    SetText(Row[4], (Net > 0 ? "+" : "") + PerMinute(Net),
            Net > 0 ? kGainColour : Net < 0 ? kLossColour : "");
    SetText(Row[5], std::to_string(At(Report.Prices)));
  }
  const std::size_t Before = Used;
  Used = Count;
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
