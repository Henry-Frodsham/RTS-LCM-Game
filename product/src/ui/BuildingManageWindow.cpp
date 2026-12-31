// Copyright (c) 2026 Henry Frodsham
#include "ui/BuildingManageWindow.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayName.h"
#include "engine/ui/UiStyle.h"
#include "engine/ui/UiTable.h"
#include "ui/ScreenLayout.h"

namespace {
// the window's top left and size in the viewport's 0-1 space, centred
// right of the city management tab
constexpr float kWidth = 0.5f;
constexpr float kHeight = 0.33f;
constexpr float kLeft = kWindowsCentreX - kWidth * 0.5f;
constexpr float kTop = 0.5f - kHeight * 0.5f;
// the X's centre, in from the window's top right corner
constexpr float kCloseInsetX = 0.015f;
constexpr float kCloseInsetY = 0.03f;
// the box of figures: clear of the window's sides, its top below the X,
// its bottom above the buttons' row, which ends clear of the window's
constexpr float kInset = 0.01f;
constexpr float kBoxTop = 0.06f;
constexpr float kButtonRow = 0.05f;
constexpr float kBoxWidth = kWidth - 2.f * kInset;
constexpr float kBoxHeight = kHeight - kBoxTop - kButtonRow - kInset;
constexpr float kTextInsetX = 0.008f;
constexpr float kTextInsetY = 0.012f;
// a line's height, in text heights, where across the box values start, and
// where across the box values start, and
// where they end, left of the pies
constexpr float kRowSpacing = 1.5f;
constexpr float kValueLeft = kBoxWidth * 0.24f;
constexpr float kValueRight = kBoxWidth * 0.44f;
// the pies' centres across the box and down it, and their radius, in
// viewport heights. each has its title above it, from just left of its edge
constexpr float kOwnershipAcross = kBoxWidth * 0.58f;
constexpr float kCostsAcross = kBoxWidth * 0.84f;
constexpr float kPieDown = kBoxHeight * 0.6f;
constexpr float kPieRadius = 0.07f;
constexpr float kTitleLeftOfPie = 0.035f;
constexpr float kTitleWidth = 0.12f;
// each line's label, and the name its value goes by
struct Figure {
  const char* Label;
  const char* Key;
};
constexpr std::array<Figure, BuildingManageWindow::kLines> kFigures = {{
    {"Level", "level"},
    {"Employment", "employment"},
    {"Revenue", "revenue"},
    {"Cashflow", "profit"},
}};

// the middle of the buttons' row
constexpr float kButtonsMiddle = kTop + kHeight - kInset - kButtonRow * 0.5f;
}  // namespace

std::string EmploymentText(const BuildingReport& Building) {
  return std::to_string(Building.Filled) + " / " +
         std::to_string(Building.Places);
}

std::string PerMinuteText(int32_t Coins, bool Sign) {
  return (Sign && Coins > 0 ? "+" : "") + std::to_string(Coins) + "/min";
}

std::vector<PieSlice> PercentSlices(
    const std::vector<std::pair<std::string, int64_t>>& Parts) {
  int64_t Total = 0;
  for (const auto& Part : Parts) Total += std::max<int64_t>(Part.second, 0);
  std::vector<PieSlice> Slices;
  if (Total <= 0) return Slices;
  for (const auto& [Name, Amount] : Parts) {
    if (Amount <= 0) continue;
    const int64_t Percent = (Amount * 100 + Total / 2) / Total;
    Slices.push_back({Name + " (" + std::to_string(Percent) + "%)", Amount,
                      UiStyle::Game().ChartColour(Slices.size())});
  }
  return Slices;
}

std::vector<PieSlice> OwnershipSlices(const BuildingReport& Building) {
  std::vector<std::pair<std::string, int64_t>> Parts;
  for (const OwnerShare& Owner : Building.Owners) {
    Parts.emplace_back(Owner.Holder, Owner.Paid);
  }
  return PercentSlices(Parts);
}

std::vector<PieSlice> CostSlices(const BuildingReport& Building) {
  std::vector<std::pair<std::string, int64_t>> Parts;
  for (const GoodCost& Good : Building.InputGoods) {
    Parts.emplace_back(Good.Good, Good.Cost);
  }
  Parts.emplace_back("Upkeep", Building.Upkeep);
  Parts.emplace_back("Wages", Building.Wages);
  return PercentSlices(Parts);
}

BuildingManageWindow::BuildingManageWindow(InputDevice* Device,
                                           EventQueue* Inbox, int ThreadId)
    : Window("city_building_manage", {kLeft, kTop}, {kWidth, kHeight},
             ThreadId, "Manage", 2),
      CloseButton(
          "city_building_manage_close", "X",
          {kLeft + kWidth - kCloseInsetX, kTop + kCloseInsetY}, Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CloseCityBuildingManageCommand{});
          },
          Inbox, ThreadId),
      FundButton(
          "city_building_manage_fund", "", {kLeft + kInset, kButtonsMiddle},
          Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CityBuildingFundPressedCommand{});
          },
          Inbox, ThreadId, 0.f),
      OpenButton(
          "city_building_manage_open", "OPEN LEVEL",
          {kLeft + kWidth * 0.5f, kButtonsMiddle}, Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CityBuildingOpenPressedCommand{});
          },
          Inbox, ThreadId, 0.5f),
      BuyButton(
          "city_building_manage_buy", "",
          {kLeft + kWidth - kInset, kButtonsMiddle}, Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CityBuildingBuyPressedCommand{});
          },
          Inbox, ThreadId, 1.f),
      OverlayName(PlayerOverlayName(ThreadId)),
      BoxName("city_building_manage_box_" + std::to_string(ThreadId)),
      OwnershipName("city_building_manage_ownership_pie_" +
                    std::to_string(ThreadId)),
      CostsName("city_building_manage_costs_pie_" + std::to_string(ThreadId)) {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kInset, kTop + kBoxTop}, {kBoxWidth, kBoxHeight}, BoxName,
      Style.GroupColour(0), OverlayName, true));
  const std::string Suffix = "_" + std::to_string(ThreadId);
  for (std::size_t i = 0; i < kLines; ++i) {
    const float Top = kTextInsetY + Style.TextHeight * kRowSpacing * i;
    const std::string Base =
        std::string("city_building_manage_") + kFigures[i].Key;
    Lines[i] = {Base + "_label" + Suffix, Base + Suffix};
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        BoxName, Lines[i][0], kFigures[i].Label, "WHITE", {kTextInsetX, Top},
        {kValueLeft - 2.f * kTextInsetX, Style.TextHeight}));
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        BoxName, Lines[i][1], "", "WHITE", {kValueLeft, Top},
        {kValueRight - kValueLeft - kTextInsetX, Style.TextHeight}));
  }
  const std::array<std::pair<const std::string*, float>, 2> Pies = {{
      {&OwnershipName, kOwnershipAcross}, {&CostsName, kCostsAcross}}};
  const std::array<const char*, 2> Titles = {"Ownership", "Costs"};
  const std::array<const char*, 2> Keys = {"ownership", "costs"};
  for (std::size_t i = 0; i < Pies.size(); ++i) {
    RS.RenderQueue->Enqueue(OverlayAddPieEvent(
        *Pies[i].first, OverlayName,
        {kLeft + kInset + Pies[i].second, kTop + kBoxTop + kPieDown},
        kPieRadius));
    TitleNames[i] = std::string("city_building_manage_") + Keys[i] +
                    "_title" + Suffix;
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        BoxName, TitleNames[i], Titles[i], "WHITE",
        {Pies[i].second - kTitleLeftOfPie, kTextInsetY},
        {kTitleWidth, Style.TextHeight}));
  }
  Window.Carry({CloseButton.BoundedNames().front(),
                FundButton.BoundedNames().front(),
                OpenButton.BoundedNames().front(),
                BuyButton.BoundedNames().front(), BoxName, OwnershipName,
                CostsName});
  Show(false);
}

void BuildingManageWindow::Open(const BuildingReport& Building) {
  Managed = Building;
  Shown = true;
  Refresh();
  Show(true);
}

void BuildingManageWindow::Update(
    const std::vector<BuildingReport>& Buildings) {
  if (!Shown) return;
  for (const BuildingReport& Each : Buildings) {
    if (Each.Name != Managed.Name || Each.Level <= 0) continue;
    Managed = Each;
    Refresh();
    return;
  }
  Close();
}

std::optional<std::string> BuildingManageWindow::ToFund() const {
  if (!Shown || Managed.Cost <= 0) return std::nullopt;
  return Managed.Name;
}

std::optional<std::string> BuildingManageWindow::ToBuy() const {
  if (!Shown || Managed.BuyPrice <= 0) return std::nullopt;
  return Managed.Name;
}

void BuildingManageWindow::Refresh() {
  Window.SetTitle(Managed.Label);
  SetText(Lines[0][1], std::to_string(Managed.Level));
  SetText(Lines[1][1], EmploymentText(Managed));
  SetText(Lines[2][1], PerMinuteText(Managed.Revenue, false));
  SetText(Lines[3][1], PerMinuteText(Managed.Profit),
          SignColour(Managed.Profit));
  SetPie(OwnershipName, OwnershipSlices(Managed), &OwnershipShown);
  SetPie(CostsName, CostSlices(Managed), &CostsShown);
  const std::string Fund = "FUND LEVEL (" + std::to_string(Managed.Cost) + ")";
  if (Fund != FundCaption) {
    FundCaption = Fund;
    FundButton.SetText(Fund);
  }
  const std::string Buy = "BUY OUT (" + std::to_string(Managed.BuyPrice) + ")";
  if (Buy != BuyCaption) {
    BuyCaption = Buy;
    BuyButton.SetText(Buy);
  }
  FundButton.ChangeVisibility(Shown && ToFund().has_value());
  OpenButton.ChangeVisibility(Shown && ToOpen().has_value());
  BuyButton.ChangeVisibility(Shown && ToBuy().has_value());
}

void BuildingManageWindow::SetText(const std::string& Name,
                                   const std::string& Text,
                                   const std::string& Colour) const {
  OverlayEditTextEvent Edit(Name, OverlayName, {-1.f, -1.f}, {-1.f, -1.f},
                            "USE_OLD", Text);
  Edit.NewTextColour = Colour;
  RenderSystem::GetInstance().RenderQueue->Enqueue(std::move(Edit));
}

void BuildingManageWindow::SetPie(const std::string& Pie,
                                  std::vector<PieSlice> Slices,
                                  std::vector<PieSlice>* Last) const {
  if (Slices == *Last) return;
  *Last = Slices;
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      OverlaySetPieEvent(Pie, OverlayName, std::move(Slices)));
}

void BuildingManageWindow::Show(bool Visible) {
  Window.ChangeVisibility(Visible);
  CloseButton.ChangeVisibility(Visible);
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, BoxName, Visible));
  for (const std::string* Name : {&OwnershipName, &CostsName}) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, *Name, Visible));
  }
  for (const std::string& Name : TitleNames) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, Name, Visible));
  }
  for (const auto& Line : Lines) {
    for (const std::string& Name : Line) {
      RS.RenderQueue->Enqueue(
          ChangeOverlayVisibilityEvent(OverlayName, Name, Visible));
    }
  }
  Shown = Visible;
  FundButton.ChangeVisibility(Visible && ToFund().has_value());
  OpenButton.ChangeVisibility(Visible && ToOpen().has_value());
  BuyButton.ChangeVisibility(Visible && ToBuy().has_value());
}
