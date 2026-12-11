// Copyright (c) 2026 Henry Frodsham
#include "ui/CityMarketWindow.h"

#include <string>
#include <vector>

#include "render/RenderSystem.h"
#include "ui/UiStyle.h"

namespace {
// the window's top left and size, centred in the viewport's 0-1 space
constexpr float kWidth = 0.4f;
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
// a line's height, in text heights, and where across the box amounts start
constexpr float kRowSpacing = 1.3f;
constexpr float kAmountColumn = 0.55f;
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
      {BoxWidth, RowHeight * kResourceCount + 2.f * kTextInsetY}, StockName,
      Style.GroupColour(0), OverlayName, true));
  Parts.push_back(StockName);

  const float AmountLeft = BoxWidth * kAmountColumn;
  for (std::size_t i = 0; i < kResourceCount; ++i) {
    const float Top = kTextInsetY + RowHeight * static_cast<float>(i);
    const std::string Base = std::string("city_market_") + kResources[i].Key;
    const std::string LabelName = Base + "_label_" + std::to_string(ThreadId);
    AmountNames[i] = Base + "_" + std::to_string(ThreadId);
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        StockName, LabelName, kResources[i].Label, "WHITE",
        {kTextInsetX, Top},
        {AmountLeft - 2.f * kTextInsetX, Style.TextHeight}));
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        StockName, AmountNames[i], "0", "WHITE", {AmountLeft, Top},
        {BoxWidth - AmountLeft - kTextInsetX, Style.TextHeight}));
    Parts.push_back(LabelName);
    Parts.push_back(AmountNames[i]);
  }
  Show(false);
}

void CityMarketWindow::ShowStock(const ResourceCounts& Stock) {
  for (std::size_t i = 0; i < kResourceCount; ++i) {
    SetText(AmountNames[i], std::to_string(Stock[i]));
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
