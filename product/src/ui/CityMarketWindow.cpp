// Copyright (c) 2026 Henry Frodsham
#include "ui/CityMarketWindow.h"

#include <array>
#include <cstdint>
#include <string>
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
// the stock box's clearance from the window's sides, its top below the X,
// and its text's clearance from the box. as on the city management tab
constexpr float kBoxInsetX = 0.01f;
constexpr float kBoxTop = 0.06f;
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
constexpr std::array<Column, 5> kColumns = {{
    {"Good", "_label", 0.f},
    {"Stock", "", 0.3f},
    {"Supply", "_supply", 0.45f},
    {"Demand", "_demand", 0.62f},
    {"Price", "_price", 0.8f},
}};

// hundredths a minute as a number to two places, "1.05"
std::string PerMinute(int32_t Hundredths) {
  const std::string Cents = std::to_string(Hundredths % 100);
  return std::to_string(Hundredths / 100) + "." +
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
      StockName("city_market_stock_" + std::to_string(ThreadId)) {
  const UiStyle& Style = UiStyle::Game();
  const float BoxWidth = kWidth - 2.f * kBoxInsetX;
  const float RowHeight = Style.TextHeight * kRowSpacing;
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kBoxInsetX, kTop + kBoxTop},
      {BoxWidth, RowHeight * (kResourceCount + 1) + 2.f * kTextInsetY},
      StockName, Style.GroupColour(0), OverlayName, true));
  Parts.push_back(StockName);

  // a line of headings, then one for each resource
  const std::string Thread = "_" + std::to_string(ThreadId);
  for (std::size_t Line = 0; Line <= kResourceCount; ++Line) {
    const float Top = kTextInsetY + RowHeight * static_cast<float>(Line);
    for (std::size_t c = 0; c < kColumns.size(); ++c) {
      const float Left = BoxWidth * kColumns[c].Left + kTextInsetX;
      const float Right = c + 1 < kColumns.size()
                              ? BoxWidth * kColumns[c + 1].Left
                              : BoxWidth - kTextInsetX;
      std::string Name;
      std::string Text;
      if (Line == 0) {
        Name = std::string("city_market_heading") + kColumns[c].Suffix;
        Text = kColumns[c].Heading;
      } else {
        const std::size_t r = Line - 1;
        Name = std::string("city_market_") + kResources[r].Key +
               kColumns[c].Suffix;
        Text = c == 0 ? kResources[r].Label : "0";
      }
      Name += Thread;
      RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
          StockName, Name, Text, "WHITE", {Left, Top},
          {Right - Left - kTextInsetX, Style.TextHeight}));
      Parts.push_back(Name);
      if (Line > 0 && c > 0) FigureNames[c - 1][Line - 1] = Name;
    }
  }
  Show(false);
}

void CityMarketWindow::ShowMarket(const MarketReport& Report) {
  for (std::size_t r = 0; r < kResourceCount; ++r) {
    SetText(FigureNames[0][r], std::to_string(Report.Stock[r]));
    SetText(FigureNames[1][r], PerMinute(Report.Supply[r]));
    SetText(FigureNames[2][r], PerMinute(Report.Demand[r]));
    SetText(FigureNames[3][r], std::to_string(Report.Prices[r]));
  }
}

void CityMarketWindow::SetText(const std::string& Name,
                               const std::string& Text) {
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditTextEvent(
      Name, OverlayName, {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD", Text));
}

void CityMarketWindow::Show(bool Visible) {
  Window.ChangeVisibility(Visible);
  CloseButton.ChangeVisibility(Visible);
  RenderSystem& RS = RenderSystem::GetInstance();
  for (const std::string& Part : Parts) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, Part, Visible));
  }
  Shown = Visible;
}
