// Copyright (c) 2026 Henry Frodsham
#include "ui/MarketOverviewWindow.h"

#include <string>
#include <utility>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayName.h"
#include "engine/ui/UiStyle.h"
#include "ui/BuildingManageWindow.h"
#include "ui/ScreenLayout.h"

namespace {
// the window's top left and size in the viewport's 0-1 space, centred
// right of the city management tab
constexpr float kWidth = 0.3f;
constexpr float kHeight = 0.33f;
constexpr float kLeft = kWindowsCentreX - kWidth * 0.5f;
constexpr float kTop = 0.5f - kHeight * 0.5f;
// the X's centre, in from the window's top right corner
constexpr float kCloseInsetX = 0.015f;
constexpr float kCloseInsetY = 0.03f;
// the box the pie sits in: clear of the window's sides, its top below the X
constexpr float kInset = 0.01f;
constexpr float kBoxTop = 0.06f;
constexpr float kBoxWidth = kWidth - 2.f * kInset;
constexpr float kBoxHeight = kHeight - kBoxTop - kInset;
constexpr float kTextInsetX = 0.008f;
constexpr float kTextInsetY = 0.012f;
// the pie's radius in viewport heights, and its centre down the box
constexpr float kPieRadius = 0.09f;
constexpr float kPieDown = kBoxHeight * 0.5f;
}  // namespace

std::vector<PieSlice> SourceSlices(const MarketReport& Market,
                                   std::size_t Good) {
  const auto At = [Good](const ResourceCounts& Counts) -> int64_t {
    return Good < Counts.size() ? Counts[Good] : 0;
  };
  std::vector<std::pair<std::string, int64_t>> Parts = {
      {"Local", At(Market.Supply)}};
  for (const MarketSource& Source : Market.Sources) {
    Parts.emplace_back(Source.City, At(Source.Amounts) * 100);
  }
  return PercentSlices(Parts);
}

std::string StockText(const MarketReport& Market, std::size_t Good) {
  return "In stock: " +
         std::to_string(Good < Market.Stock.size() ? Market.Stock[Good] : 0);
}

MarketOverviewWindow::MarketOverviewWindow(InputDevice* Device,
                                           EventQueue* Inbox, int ThreadId)
    : Window("city_market_overview", {kLeft, kTop}, {kWidth, kHeight},
             ThreadId, "Overview", 2),
      CloseButton(
          "city_market_overview_close", "X",
          {kLeft + kWidth - kCloseInsetX, kTop + kCloseInsetY}, Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CloseCityMarketOverviewCommand{});
          },
          Inbox, ThreadId),
      OverlayName(PlayerOverlayName(ThreadId)),
      BoxName("city_market_overview_box_" + std::to_string(ThreadId)),
      PieName("city_market_overview_pie_" + std::to_string(ThreadId)),
      HeadingName("city_market_overview_heading_" + std::to_string(ThreadId)),
      StockName("city_market_overview_stock_" + std::to_string(ThreadId)) {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kInset, kTop + kBoxTop}, {kBoxWidth, kBoxHeight}, BoxName,
      Style.GroupColour(0), OverlayName, true));
  RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
      BoxName, HeadingName, "Sourced from", "WHITE",
      {kTextInsetX, kTextInsetY},
      {kBoxWidth - 2.f * kTextInsetX, Style.TextHeight}));
  RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
      BoxName, StockName, "", "WHITE",
      {kTextInsetX, kBoxHeight - kTextInsetY - Style.TextHeight},
      {kBoxWidth - 2.f * kTextInsetX, Style.TextHeight}));
  RS.RenderQueue->Enqueue(OverlayAddPieEvent(
      PieName, OverlayName,
      {kLeft + kInset + kBoxWidth * 0.5f, kTop + kBoxTop + kPieDown},
      kPieRadius));
  Window.Carry({CloseButton.BoundedNames().front(), BoxName, PieName});
  Show(false);
}

void MarketOverviewWindow::Open(const std::string& Title,
                                std::vector<PieSlice> Slices,
                                const std::string& Stock) {
  Window.SetTitle(Title);
  Update(std::move(Slices), Stock);
  Show(true);
}

void MarketOverviewWindow::Update(std::vector<PieSlice> Slices,
                                  const std::string& Stock) {
  RenderSystem& RS = RenderSystem::GetInstance();
  if (Stock != LastStock) {
    LastStock = Stock;
    RS.RenderQueue->Enqueue(
        OverlayEditTextEvent(StockName, OverlayName, {-1.f, -1.f},
                             {-1.f, -1.f}, "USE_OLD", Stock));
  }
  if (Slices == Last) return;
  Last = Slices;
  RS.RenderQueue->Enqueue(
      OverlaySetPieEvent(PieName, OverlayName, std::move(Slices)));
}

void MarketOverviewWindow::Show(bool Visible) {
  Window.ChangeVisibility(Visible);
  CloseButton.ChangeVisibility(Visible);
  RenderSystem& RS = RenderSystem::GetInstance();
  for (const std::string* Name :
       {&BoxName, &PieName, &HeadingName, &StockName}) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, *Name, Visible));
  }
  Shown = Visible;
}
