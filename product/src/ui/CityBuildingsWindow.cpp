// Copyright (c) 2026 Henry Frodsham
#include "ui/CityBuildingsWindow.h"

#include <algorithm>
#include <cstdlib>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "render/RenderSystem.h"
#include "ui/UiStyle.h"

namespace {
// the window's top left and size, centred in the viewport's 0-1 space
constexpr float kWidth = 0.7f;
constexpr float kHeight = 0.7f;
constexpr float kLeft = 0.5f - kWidth * 0.5f;
constexpr float kTop = 0.5f - kHeight * 0.5f;
// the X's centre, in from the window's top right corner
constexpr float kCloseInsetX = 0.015f;
constexpr float kCloseInsetY = 0.03f;
// the scroll bar down the window's left, and the box right of it: clear of
// the window's sides, their tops below the X, to its bottom. the box's text
// clear of the box, as on the market window
constexpr float kBoxInsetX = 0.01f;
constexpr float kBoxTop = 0.06f;
constexpr float kBoxHeight = kHeight - kBoxTop - kBoxInsetX;
constexpr float kBarWidth = 0.012f;
constexpr float kBoxLeft = kBoxInsetX + kBarWidth + kBoxInsetX;
constexpr float kBoxWidth = kWidth - kBoxLeft - kBoxInsetX;
constexpr float kTextInsetX = 0.008f;
constexpr float kTextInsetY = 0.012f;
// a line's height, in text heights
constexpr float kRowSpacing = 1.5f;
// where across the box values start, and how wide they are, then details
constexpr float kValueLeft = kBoxWidth * 0.42f;
constexpr float kValueWidth = 0.07f;
constexpr float kDetailLeft = kValueLeft + kValueWidth + kTextInsetX;
constexpr float kDetailWidth = 0.15f;
// the buy button's right edge, in from the fund button's
constexpr float kBuyInset = 0.075f;

std::string OutOf(int32_t Filled, int32_t Of) {
  return std::to_string(Filled) + " / " + std::to_string(Of);
}

// hundredths as money: 150 is "1.50"
std::string Money(int32_t Hundredths) {
  const std::string Cents = std::to_string(std::abs(Hundredths % 100));
  return (Hundredths < 0 ? "-" : "") +
         std::to_string(std::abs(Hundredths / 100)) + "." +
         (Cents.size() < 2 ? "0" : "") + Cents;
}

// a building's profit a minute and the state's share of it: "+12/min,
// 75% state"
std::string DetailOf(const BuildingReport& Building) {
  return (Building.Profit >= 0 ? "+" : "") + std::to_string(Building.Profit) +
         "/min, " + std::to_string(Building.StateShare) + "% state";
}
}  // namespace

CityBuildingsWindow::CityBuildingsWindow(InputDevice* Device, EventQueue* Inbox,
                                         int ThreadId)
    : Device(Device),
      Inbox(Inbox),
      Window("city_buildings_window", {kLeft, kTop}, {kWidth, kHeight},
             ThreadId),
      CloseButton(
          "city_buildings_close", "X",
          {kLeft + kWidth - kCloseInsetX, kTop + kCloseInsetY}, Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CloseCityBuildingsCommand{});
          },
          Inbox, ThreadId),
      Bar("city_buildings_scroll", {kLeft + kBoxInsetX, kTop + kBoxTop},
          {kBarWidth, kBoxHeight}, ThreadId),
      Thread(ThreadId),
      OverlayName("UI_Overlay_" + std::to_string(ThreadId)),
      BoxName("city_buildings_box_" + std::to_string(ThreadId)) {
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kBoxLeft, kTop + kBoxTop}, {kBoxWidth, kBoxHeight}, BoxName,
      UiStyle::Game().GroupColour(0), OverlayName, true));
  Show(false);
}

CityBuildingsWindow::Line& CityBuildingsWindow::LineFor(std::size_t Index) {
  const UiStyle& Style = UiStyle::Game();
  while (Lines.size() <= Index) {
    const float Top =
        kTextInsetY + Style.TextHeight * kRowSpacing * Lines.size();
    const std::string Base = "city_buildings_" + std::to_string(Lines.size());
    const std::string Suffix = "_" + std::to_string(Thread);
    Line Row{Base + "_label" + Suffix, Base + Suffix,
             Base + "_detail" + Suffix};
    RenderSystem& RS = RenderSystem::GetInstance();
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        BoxName, Row.Label, "", "WHITE", {kTextInsetX, Top},
        {kValueLeft - 2.f * kTextInsetX, Style.TextHeight}));
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        BoxName, Row.Value, "", "WHITE", {kValueLeft, Top},
        {kValueWidth, Style.TextHeight}));
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        BoxName, Row.Detail, "", "WHITE", {kDetailLeft, Top},
        {kDetailWidth, Style.TextHeight}));
    Lines.push_back(Row);
    ShowLine(Lines.back(), false);
  }
  return Lines[Index];
}

CityBuildingsWindow::Fund& CityBuildingsWindow::FundFor(std::size_t Index) {
  const UiStyle& Style = UiStyle::Game();
  while (Funds.size() <= Index) {
    const std::size_t At = Funds.size();
    // beside its building's line, the line after the total
    const float Middle = kTop + kBoxTop + kTextInsetY +
                         Style.TextHeight * kRowSpacing * (At + 1) +
                         Style.TextHeight * 0.5f;
    Fund Each;
    Each.Button = std::make_unique<GenericButton>(
        "city_buildings_fund_" + std::to_string(At), "",
        std::vector<float>{kLeft + kWidth - kBoxInsetX - kTextInsetX, Middle},
        Device,
        [At](EventQueue& Queue, float, float) {
          Queue.Enqueue(CityBuildingFundPressedCommand{At});
        },
        Inbox, Thread, 1.f);
    Each.Button->ChangeVisibility(false);
    Each.Buy = std::make_unique<GenericButton>(
        "city_buildings_buy_" + std::to_string(At), "",
        std::vector<float>{
            kLeft + kWidth - kBoxInsetX - kTextInsetX - kBuyInset, Middle},
        Device,
        [At](EventQueue& Queue, float, float) {
          Queue.Enqueue(CityBuildingBuyPressedCommand{At});
        },
        Inbox, Thread, 1.f);
    Each.Buy->ChangeVisibility(false);
    Funds.push_back(std::move(Each));
  }
  return Funds[Index];
}

const BuildingReport* CityBuildingsWindow::BuildingAt(std::size_t Slot) const {
  // the Slot'th button sits beside the line after it, under the total
  const std::size_t Building = FirstShown() + Slot;
  if (Slot + 1 >= Used || Building >= Reports.size()) return nullptr;
  return &Reports[Building];
}

std::optional<std::string> CityBuildingsWindow::BuildingOn(
    std::size_t Slot) const {
  const BuildingReport* Building = BuildingAt(Slot);
  if (!Building || Building->Cost <= 0) return std::nullopt;
  return Building->Name;
}

std::optional<std::string> CityBuildingsWindow::BuildingToBuy(
    std::size_t Slot) const {
  const BuildingReport* Building = BuildingAt(Slot);
  if (!Building || Building->BuyPrice <= 0) return std::nullopt;
  return Building->Name;
}

void CityBuildingsWindow::ShowBuildings(const CityBuildingsEvent& Buildings) {
  Rows.clear();
  int32_t Filled = 0;
  int32_t Places = 0;
  for (const BuildingReport& Building : Buildings.Buildings) {
    Filled += Building.Filled;
    Places += Building.Places;
  }
  Rows.push_back({"Jobs", OutOf(Filled, Places), ""});
  for (const BuildingReport& Building : Buildings.Buildings) {
    Rows.push_back({Building.Label + " (level " +
                        std::to_string(Building.Level) + ")",
                    OutOf(Building.Filled, Building.Places),
                    DetailOf(Building)});
  }
  Reports = Buildings.Buildings;
  int32_t Idle = 0;
  for (const int32_t Heads : Buildings.Idle) Idle += Heads;
  Rows.push_back({"UNEMPLOYED", std::to_string(Idle), ""});
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    Rows.push_back({kSocialClassNames[c].Label,
                    std::to_string(Buildings.Idle[c]),
                    "wage " + Money(Buildings.Wages[c])});
  }
  Refresh();
}

void CityBuildingsWindow::Scroll(float Notches) {
  const std::size_t Before = FirstShown();
  Offset = std::clamp(Offset - Notches, 0.f, MaxOffset());
  if (FirstShown() != Before) Refresh();
}

std::size_t CityBuildingsWindow::Fit() {
  return UiStyle::Game().LinesIn(kBoxHeight, kRowSpacing, kTextInsetY);
}

float CityBuildingsWindow::MaxOffset() const {
  return Rows.size() > Fit() ? static_cast<float>(Rows.size() - Fit()) : 0.f;
}

void CityBuildingsWindow::Refresh() {
  Offset = std::min(Offset, MaxOffset());
  const std::size_t First = FirstShown();
  const std::size_t Shows = std::min(Rows.size(), Fit());
  for (std::size_t i = 0; i < Shows; ++i) {
    const Line& Row = LineFor(i);
    SetText(Row.Label, Rows[First + i].Label);
    SetText(Row.Value, Rows[First + i].Value);
    SetText(Row.Detail, Rows[First + i].Detail);
  }
  Bar.Show(First, Shows, Rows.size());
  const std::size_t Before = Used;
  Used = Shows;
  for (std::size_t i = 0; i < Lines.size(); ++i) {
    // only lines that came or went change
    if ((i < Used) != (i < Before)) ShowLine(Lines[i], Shown && i < Used);
  }
  ShowFunds();
}

void CityBuildingsWindow::SetText(const std::string& Name,
                                  const std::string& Text) const {
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditTextEvent(
      Name, OverlayName, {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD", Text));
}

void CityBuildingsWindow::ShowLine(const Line& Row, bool Visible) const {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, Row.Label, Visible));
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, Row.Value, Visible));
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, Row.Detail, Visible));
}

void CityBuildingsWindow::ShowFunds() {
  // a button for each line shown a building can be beside
  const std::size_t Beside = std::min(Used > 0 ? Used - 1 : 0, Reports.size());
  if (Beside > 0) FundFor(Beside - 1);
  for (std::size_t i = 0; i < Funds.size(); ++i) {
    Fund& Each = Funds[i];
    const BuildingReport* Building = BuildingAt(i);
    if (Building) {
      const std::string Caption = "+" + std::to_string(Building->Cost);
      if (Each.Caption != Caption) {
        Each.Caption = Caption;
        Each.Button->SetText(Caption);
      }
      const std::string BuyCaption =
          "BUY " + std::to_string(Building->BuyPrice);
      if (Each.BuyCaption != BuyCaption) {
        Each.BuyCaption = BuyCaption;
        Each.Buy->SetText(BuyCaption);
      }
    }
    Each.Button->ChangeVisibility(Shown && BuildingOn(i).has_value());
    Each.Buy->ChangeVisibility(Shown && BuildingToBuy(i).has_value());
  }
}

void CityBuildingsWindow::Show(bool Visible) {
  Window.ChangeVisibility(Visible);
  CloseButton.ChangeVisibility(Visible);
  Bar.ChangeVisibility(Visible);
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, BoxName, Visible));
  for (std::size_t i = 0; i < Used; ++i) {
    ShowLine(Lines[i], Visible);
  }
  Shown = Visible;
  ShowFunds();
}
