// Copyright (c) 2026 Henry Frodsham
#include "ui/CityBuildingsWindow.h"

#include <algorithm>
#include <array>
#include <memory>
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
constexpr float kWidth = 0.7f;
constexpr float kHeight = 0.7f;
constexpr float kLeft = kWindowsCentreX - kWidth * 0.5f;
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
// a line's height, in text heights, room for a button on it
constexpr float kRowSpacing = 1.5f;
// each column: its heading, the name its cells go by, and where across the
// box it starts, the MANAGE buttons' last
struct Column {
  const char* Heading;
  const char* Key;
  float Left;
};
enum ColumnIndex { kBuilding, kLevel, kEmployment, kProfit };
constexpr std::array<Column, CityBuildingsWindow::kColumns> kTable = {{
    {"Building", "label", 0.f},
    {"Level", "level", 0.4f},
    {"Employment", "employment", 0.52f},
    {"Cashflow", "profit", 0.69f},
}};
constexpr float kButtonsLeft = 0.86f;

// where column c's text starts across the box, and how wide it is
float CellLeft(std::size_t c) {
  return kBoxWidth * kTable[c].Left + kTextInsetX;
}
float CellWidth(std::size_t c) {
  const float Right = c + 1 < kTable.size() ? kTable[c + 1].Left
                                              : kButtonsLeft;
  return kBoxWidth * Right - CellLeft(c) - kTextInsetX;
}
}  // namespace

CityBuildingsWindow::CityBuildingsWindow(InputDevice* Device, EventQueue* Inbox,
                                         int ThreadId)
    : Device(Device),
      Inbox(Inbox),
      Window("city_buildings_window", {kLeft, kTop}, {kWidth, kHeight},
             ThreadId, "Buildings", 1),
      CloseButton(
          "city_buildings_close", "X",
          {kLeft + kWidth - kCloseInsetX, kTop + kCloseInsetY}, Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CloseCityBuildingsCommand{});
          },
          Inbox, ThreadId),
      Bar("city_buildings_scroll", {kLeft + kBoxInsetX, kTop + kBoxTop},
          {kBarWidth, kBoxHeight}, ThreadId),
      Managing(Device, Inbox, ThreadId),
      Thread(ThreadId),
      OverlayName(PlayerOverlayName(ThreadId)),
      BoxName("city_buildings_box_" + std::to_string(ThreadId)) {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kBoxLeft, kTop + kBoxTop}, {kBoxWidth, kBoxHeight}, BoxName,
      Style.GroupColour(0), OverlayName, true));
  Parts.push_back(BoxName);
  const std::string Suffix = "_" + std::to_string(ThreadId);
  std::vector<float> Lefts;
  for (const Column& Each : kTable) Lefts.push_back(kBoxWidth * Each.Left);
  Lefts.push_back(kBoxWidth * kButtonsLeft);
  // drawn before the text, so the heading band is behind it
  for (std::string& Rule : DrawTableRules(
           {BoxName, "city_buildings_rules", Suffix, Lefts, kBoxWidth,
            kBoxHeight, kTextInsetY, Style.TextHeight * kRowSpacing,
            Fit() + 1})) {
    Parts.push_back(std::move(Rule));
  }
  for (std::size_t c = 0; c < kTable.size(); ++c) {
    Parts.push_back(std::string("city_buildings_heading_") + kTable[c].Key +
                    Suffix);
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        BoxName, Parts.back(), kTable[c].Heading, "WHITE",
        {CellLeft(c), kTextInsetY}, {CellWidth(c), Style.TextHeight}));
  }
  Window.Carry({CloseButton.BoundedNames().front(),
                Bar.BoundedNames().front(), BoxName});
  Show(false);
}

CityBuildingsWindow::Line& CityBuildingsWindow::LineFor(std::size_t Index) {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem& RS = RenderSystem::GetInstance();
  while (Lines.size() <= Index) {
    const std::size_t At = Lines.size();
    // below the headings' line
    const float Top = kTextInsetY + Style.TextHeight * kRowSpacing *
                                        static_cast<float>(At + 1);
    const std::string Base = "city_buildings_" + std::to_string(At) + "_";
    const std::string Suffix = "_" + std::to_string(Thread);
    Line Row;
    for (std::size_t c = 0; c < kTable.size(); ++c) {
      Row.Cells[c] = Base + kTable[c].Key + Suffix;
      RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
          BoxName, Row.Cells[c], "", "WHITE", {CellLeft(c), Top},
          {CellWidth(c), Style.TextHeight}));
    }
    // at the box's right, centred on its line with a quarter of the
    // line's spare height clear above and below. FUND takes MANAGE's place
    const std::vector<float> Place = {
        kLeft + kBoxLeft + kBoxWidth - kTextInsetX,
        kTop + kBoxTop + Top + Style.TextHeight * 0.5f};
    const float Padding = Style.TextHeight * (kRowSpacing - 1.f) * 0.25f;
    Row.Button = std::make_unique<GenericButton>(
        "city_buildings_manage_" + std::to_string(At), "MANAGE", Place, Device,
        [At](EventQueue& Queue, float, float) {
          Queue.Enqueue(CityBuildingManagePressedCommand{At});
        },
        Inbox, Thread, 1.f, Padding);
    Row.Fund = std::make_unique<GenericButton>(
        "city_buildings_fund_" + std::to_string(At), "", Place, Device,
        [At](EventQueue& Queue, float, float) {
          Queue.Enqueue(CityBuildingLineFundPressedCommand{At});
        },
        Inbox, Thread, 1.f, Padding);
    Window.Carry(Row.Button->BoundedNames());
    Window.Carry(Row.Fund->BoundedNames());
    Lines.push_back(std::move(Row));
    ShowLine(Lines.back(), false);
  }
  return Lines[Index];
}

void CityBuildingsWindow::Manage(std::size_t Slot) {
  const std::size_t Building = FirstShown() + Slot;
  if (Slot >= Used || Building >= Reports.size() ||
      Reports[Building].Level <= 0) {
    return;
  }
  Managing.Open(Reports[Building]);
}

bool CityBuildingsWindow::CanFund(const BuildingReport& Building) {
  return Building.Level <= 0 && Building.Cost > 0 && !Building.Investing;
}

std::optional<std::string> CityBuildingsWindow::ToFundAt(
    std::size_t Slot) const {
  const std::size_t Building = FirstShown() + Slot;
  if (!Shown || Slot >= Used || Building >= Reports.size() ||
      !CanFund(Reports[Building])) {
    return std::nullopt;
  }
  return Reports[Building].Name;
}

void CityBuildingsWindow::ShowBuildings(const CityBuildingsEvent& Buildings) {
  // those built first, each group in the order sent
  Reports = Buildings.Buildings;
  std::stable_partition(
      Reports.begin(), Reports.end(),
      [](const BuildingReport& Building) { return Building.Level > 0; });
  Managing.Update(Reports);
  Refresh();
}

void CityBuildingsWindow::Scroll(float Notches) {
  const std::size_t Before = FirstShown();
  Offset = std::clamp(Offset - Notches, 0.f, MaxOffset());
  if (FirstShown() != Before) Refresh();
}

std::size_t CityBuildingsWindow::Fit() {
  // the headings take the box's first line
  return UiStyle::Game().LinesIn(kBoxHeight, kRowSpacing, kTextInsetY) - 1;
}

float CityBuildingsWindow::MaxOffset() const {
  return Reports.size() > Fit() ? static_cast<float>(Reports.size() - Fit())
                                : 0.f;
}

void CityBuildingsWindow::Refresh() {
  Offset = std::min(Offset, MaxOffset());
  const std::size_t First = FirstShown();
  const std::size_t Shows = std::min(Reports.size(), Fit());
  std::vector<bool> Changed(Shows, false);
  for (std::size_t i = 0; i < Shows; ++i) {
    Line& Row = LineFor(i);
    const BuildingReport& Building = Reports[First + i];
    const bool Unbuilt = Building.Level <= 0;
    const bool Fundable = CanFund(Building);
    SetText(Row.Cells[kBuilding], Building.Label);
    SetText(Row.Cells[kLevel], std::to_string(Building.Level));
    SetText(Row.Cells[kEmployment],
            Unbuilt ? "n/a" : EmploymentText(Building));
    SetText(Row.Cells[kProfit],
            Unbuilt ? "n/a" : PerMinuteText(Building.Profit),
            Unbuilt ? "" : SignColour(Building.Profit));
    const std::string Funds = "FUND (" + std::to_string(Building.Cost) + ")";
    if (Fundable && Funds != Row.Funds) {
      Row.Funds = Funds;
      Row.Fund->SetText(Funds);
    }
    // the buttons change with what the line shows
    Changed[i] = Unbuilt != Row.Unbuilt || Fundable != Row.Fundable;
    Row.Unbuilt = Unbuilt;
    Row.Fundable = Fundable;
  }
  Bar.Show(First, Shows, Reports.size());
  const std::size_t Before = Used;
  Used = Shows;
  for (std::size_t i = 0; i < Lines.size(); ++i) {
    // only lines that came or went, or changed their buttons, change
    if ((i < Used) != (i < Before) || (i < Used && Changed[i])) {
      ShowLine(Lines[i], Shown && i < Used);
    }
  }
}

void CityBuildingsWindow::SetText(const std::string& Name,
                                  const std::string& Text,
                                  const std::string& Colour) const {
  OverlayEditTextEvent Edit(Name, OverlayName, {-1.f, -1.f}, {-1.f, -1.f},
                            "USE_OLD", Text);
  Edit.NewTextColour = Colour;
  RenderSystem::GetInstance().RenderQueue->Enqueue(std::move(Edit));
}

void CityBuildingsWindow::ShowLine(const Line& Row, bool Visible) const {
  RenderSystem& RS = RenderSystem::GetInstance();
  for (const std::string& Cell : Row.Cells) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, Cell, Visible));
  }
  Row.Button->ChangeVisibility(Visible && !Row.Unbuilt);
  Row.Fund->ChangeVisibility(Visible && Row.Fundable);
}

void CityBuildingsWindow::Show(bool Visible) {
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
  if (!Visible) Managing.Close();
  Shown = Visible;
}
