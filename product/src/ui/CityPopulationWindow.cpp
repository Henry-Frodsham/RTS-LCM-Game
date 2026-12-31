// Copyright (c) 2026 Henry Frodsham
#include "ui/CityPopulationWindow.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayName.h"
#include "engine/ui/UiStyle.h"
#include "engine/ui/UiTable.h"
#include "sim/CityResources.h"
#include "ui/BuildingManageWindow.h"
#include "ui/ScreenLayout.h"

namespace {
// the window's top left and size in the viewport's 0-1 space, centred
// right of the city management tab
constexpr float kWidth = 0.55f;
constexpr float kHeight = 0.55f;
constexpr float kLeft = kWindowsCentreX - kWidth * 0.5f;
constexpr float kTop = 0.5f - kHeight * 0.5f;
// the X's centre, in from the window's top right corner
constexpr float kCloseInsetX = 0.015f;
constexpr float kCloseInsetY = 0.03f;
// the box: clear of the window's sides, its top below the X, to its bottom.
// its text clear of the box, as on the buildings window
constexpr float kBoxInsetX = 0.01f;
constexpr float kBoxTop = 0.06f;
constexpr float kBoxWidth = kWidth - 2.f * kBoxInsetX;
constexpr float kBoxHeight = kHeight - kBoxTop - kBoxInsetX;
constexpr float kTextInsetX = 0.008f;
constexpr float kTextInsetY = 0.012f;
// a line's height, in text heights
constexpr float kRowSpacing = 1.5f;
// the pie of the classes under the table, in the box's middle: its radius
// as a share of the viewport's height, and its centre's drop from the box's
// top, clear of the table above it
constexpr float kPieRadius = 0.09f;
constexpr float kPieDown = 0.27f + 0.015f + kPieRadius;
// the three pies' centres across the box, as shares of its width, with a title
// above each, clear of the table
constexpr float kTypesAcross = 0.18f;
constexpr float kSpreadAcross = 0.5f;
constexpr float kEarningsAcross = 0.82f;
constexpr float kTitleLeftOfPie = 0.04f;
constexpr float kTitleWidth = 0.16f;
constexpr float kTitleTop = kPieDown - kPieRadius - 0.025f - 0.003f;
// where each column starts across the box, as a share of its width: the
// class's, then each figure's
using Shares = std::array<float, CityPopulationWindow::kColumns>;
constexpr Shares kColumnShares{0.f, 0.22f, 0.36f, 0.5f, 0.66f, 0.82f};
using Columns = std::array<const char*, CityPopulationWindow::kColumns>;
constexpr Columns kHeadings{
    "CLASS", "HEADS", "LIVING", "INCOME", "SAVINGS",
    "NEEDS MET"};  // NOLINT(whitespace/indent_namespace)
constexpr Columns kKeys{"label", "heads", "living", "income", "savings", "met"};
}  // namespace

CityPopulationWindow::CityPopulationWindow(InputDevice* Device,
                                           EventQueue* Inbox, int ThreadId)
    : Window("city_population_window", {kLeft, kTop}, {kWidth, kHeight},
             ThreadId, "Population", 1),
      CloseButton(
          "city_population_close", "X",
          {kLeft + kWidth - kCloseInsetX, kTop + kCloseInsetY}, Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CloseCityPopulationCommand{});
          },
          Inbox, ThreadId),
      OverlayName(PlayerOverlayName(ThreadId)),
      BoxName("city_population_box_" + std::to_string(ThreadId)),
      PieName("city_population_pie_" + std::to_string(ThreadId)),
      SpreadName("city_population_spread_" + std::to_string(ThreadId)),
      TypesTitleName("city_population_types_title_" +
                     std::to_string(ThreadId)),
      SpreadTitleName("city_population_spread_title_" +
                      std::to_string(ThreadId)),
      EarningsName("city_population_earnings_" + std::to_string(ThreadId)),
      EarningsTitleName("city_population_earnings_title_" +
                        std::to_string(ThreadId)) {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kBoxInsetX, kTop + kBoxTop},
      {kBoxWidth, kBoxHeight}, BoxName, Style.GroupColour(0), OverlayName,
      true));
  const std::array<std::pair<const std::string*, float>, 3> Pies = {
      {{&PieName, kTypesAcross},
       {&SpreadName, kSpreadAcross},
       {&EarningsName, kEarningsAcross}}};
  for (const auto& [Name, Across] : Pies) {
    RS.RenderQueue->Enqueue(OverlayAddPieEvent(
        *Name, OverlayName,
        {kLeft + kBoxInsetX + kBoxWidth * Across, kTop + kBoxTop + kPieDown},
        kPieRadius));
  }
  RS.RenderQueue->Enqueue(OverlayPiePressEvent(
      PieName, OverlayName,
      [](EventQueue& Queue, int32_t Class) {
        Queue.Enqueue(CityPopulationClassPressedCommand{Class});
      },
      Inbox));
  const std::array<std::pair<const std::string*, const char*>, 3> Titles = {
      {{&TypesTitleName, "Types"},
       {&SpreadTitleName, ""},
       {&EarningsTitleName, ""}}};
  for (std::size_t i = 0; i < Titles.size(); ++i) {
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        BoxName, *Titles[i].first, Titles[i].second, "WHITE",
        {kBoxWidth * Pies[i].second - kTitleLeftOfPie, kTitleTop},
        {kTitleWidth, Style.TextHeight}));
  }
  const std::string Suffix = "_" + std::to_string(ThreadId);
  std::vector<float> Lefts;
  for (const float Share : kColumnShares) Lefts.push_back(kBoxWidth * Share);
  // drawn before the text, so the heading band is behind it
  Rules = DrawTableRules(
      {BoxName, "city_population_rules", Suffix, Lefts, kBoxWidth,
       kBoxHeight, kTextInsetY, Style.TextHeight * kRowSpacing,
       kSocialClassCount + 1});
  for (std::size_t Row = 0; Row <= kSocialClassCount; ++Row) {
    const float Top = kTextInsetY + Style.TextHeight * kRowSpacing * Row;
    std::array<std::string, kColumns> Names;
    for (std::size_t Column = 0; Column < kColumns; ++Column) {
      const float Left = Lefts[Column] + kTextInsetX;
      const float Right = Column + 1 < kColumns ? Lefts[Column + 1] : kBoxWidth;
      Names[Column] = "city_population_" + std::to_string(Row) + "_" +
                      kKeys[Column] + Suffix;
      const std::string Text =
          Row == 0 ? kHeadings[Column]
          : Column == 0 ? kSocialClassNames[Row - 1].Label
                        : "";
      RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
          BoxName, Names[Column], Text, "WHITE", {Left, Top},
          {Right - Left - kTextInsetX, Style.TextHeight}));
    }
    Lines.push_back(Names);
  }
  std::vector<std::string> Carried = CloseButton.BoundedNames();
  Carried.push_back(BoxName);
  Carried.push_back(PieName);
  Carried.push_back(SpreadName);
  Carried.push_back(EarningsName);
  Window.Carry(std::move(Carried));
  Show(false);
}

void CityPopulationWindow::ShowPopulation(const CityPopulationEvent& People) {
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    const std::array<std::string, kColumns>& Line = Lines[c + 1];
    SetText(Line[1], std::to_string(People.Heads[c]));
    // a whole stratum is 100
    SetText(Line[2], std::to_string(People.Living[c] * 100 / kWholeShare));
    SetText(Line[3], HundredthsText(People.Income[c]));
    SetText(Line[4], std::to_string(People.Savings[c]));
    // a whole percent, rounded down so a class short of anything never shows
    // 100
    SetText(Line[5], People.Heads[c] > 0
                         ? std::to_string(std::max(People.Met[c], 0) * 100 /
                                          kWholeShare) +
                               "%"
                         : "-");
  }
  Invests = People.Invests;
  Spread = People.Spread;
  Earnings = People.Earnings;
  ShowSpread();
  ShowEarnings();
  std::vector<std::pair<std::string, int64_t>> Parts;
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    Parts.emplace_back(kSocialClassNames[c].Label, People.Heads[c]);
  }
  std::vector<PieSlice> Slices = PercentSlices(Parts);
  // a slice stands for its class: PercentSlices leaves out those with no heads
  std::size_t Next = 0;
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    if (People.Heads[c] > 0) Slices[Next++].Id = static_cast<int32_t>(c);
  }
  if (Slices == PieShown) return;
  PieShown = Slices;
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      OverlaySetPieEvent(PieName, OverlayName, std::move(Slices)));
}

void CityPopulationWindow::SelectClass(int32_t Class) {
  Selected = Class >= 0 && Class < static_cast<int32_t>(kSocialClassCount)
                 ? Class
                 : -1;
  ShowSpread();
  ShowEarnings();
}

void CityPopulationWindow::ShowSpread() {
  std::vector<PieSlice> Slices;
  std::string Title;
  if (Selected >= 0) {
    const auto Class = static_cast<std::size_t>(Selected);
    std::vector<std::pair<std::string, int64_t>> Parts;
    for (const SpreadShare& Part : Spread[Class]) {
      Parts.emplace_back(Part.Label, Part.Amount);
    }
    Slices = PercentSlices(Parts);
    Title = std::string(kSocialClassNames[Class].Label) +
            (Invests[Class] > 0 ? " investments" : " employment");
  }
  if (Title != SpreadTitleShown) {
    SpreadTitleShown = Title;
    SetText(SpreadTitleName, Title);
  }
  if (Slices == SpreadShown) return;
  SpreadShown = Slices;
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      OverlaySetPieEvent(SpreadName, OverlayName, std::move(Slices)));
}

void CityPopulationWindow::ShowEarnings() {
  std::vector<PieSlice> Slices;
  std::string Title;
  if (Selected >= 0) {
    const auto Class = static_cast<std::size_t>(Selected);
    std::vector<std::pair<std::string, int64_t>> Parts;
    for (const SpreadShare& Part : Earnings[Class]) {
      Parts.emplace_back(Part.Label, Part.Amount);
    }
    Slices = PercentSlices(Parts);
    Title = std::string(kSocialClassNames[Class].Label) + " income";
  }
  if (Title != EarningsTitleShown) {
    EarningsTitleShown = Title;
    SetText(EarningsTitleName, Title);
  }
  if (Slices == EarningsShown) return;
  EarningsShown = Slices;
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      OverlaySetPieEvent(EarningsName, OverlayName, std::move(Slices)));
}

void CityPopulationWindow::SetText(const std::string& Name,
                                   const std::string& Text) const {
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditTextEvent(
      Name, OverlayName, {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD", Text));
}

void CityPopulationWindow::Show(bool Visible) {
  Window.ChangeVisibility(Visible);
  CloseButton.ChangeVisibility(Visible);
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, BoxName, Visible));
  for (const std::string* Name :
       {&PieName, &SpreadName, &EarningsName, &TypesTitleName,
        &SpreadTitleName, &EarningsTitleName}) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, *Name, Visible));
  }
  for (const std::string& Rule : Rules) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, Rule, Visible));
  }
  for (const auto& Line : Lines) {
    for (const std::string& Name : Line) {
      RS.RenderQueue->Enqueue(
          ChangeOverlayVisibilityEvent(OverlayName, Name, Visible));
    }
  }
  Shown = Visible;
}
