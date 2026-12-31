// Copyright (c) 2026 Henry Frodsham
#include "ui/CityConstructionWindow.h"

#include <algorithm>
#include <array>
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
constexpr float kWidth = 0.6f;
constexpr float kHeight = 0.5f;
constexpr float kLeft = kWindowsCentreX - kWidth * 0.5f;
constexpr float kTop = 0.5f - kHeight * 0.5f;
// the X's centre, in from the window's top right corner
constexpr float kCloseInsetX = 0.015f;
constexpr float kCloseInsetY = 0.03f;
// the box the table sits in, clear of the window's sides and bottom, its top
// below the X
constexpr float kBoxInsetX = 0.01f;
constexpr float kBoxTop = 0.06f;
constexpr float kBoxHeight = kHeight - kBoxTop - kBoxInsetX;
// the scroll bar down the window's left, and the box right of it
constexpr float kBarWidth = 0.012f;
constexpr float kBoxLeft = kBoxInsetX + kBarWidth + kBoxInsetX;
constexpr float kBoxWidth = kWidth - kBoxLeft - kBoxInsetX;
constexpr float kTextInsetX = 0.008f;
constexpr float kTextInsetY = 0.012f;
constexpr float kRowSpacing = 1.5f;
// each column: its heading, the name its cells go by, and where across the
// box it starts
struct Column {
  const char* Heading;
  const char* Key;
  float Left;
};
constexpr std::array<Column, CityConstructionWindow::kColumns> kTable = {{
    {"Building", "what", 0.f},
    {"Paid by", "payer", 0.4f},
    {"Progress", "progress", 0.8f},
}};

float CellLeft(std::size_t c) {
  return kBoxWidth * kTable[c].Left + kTextInsetX;
}
float CellWidth(std::size_t c) {
  const float Right = c + 1 < kTable.size() ? kTable[c + 1].Left : 1.f;
  return kBoxWidth * Right - CellLeft(c) - kTextInsetX;
}

// how far a thing is, or why it isn't being built
std::string ProgressText(const ConstructionReport& Item, bool First) {
  if (Item.Open) return "open to investors";
  if (First) return std::to_string(Item.Percent) + "%";
  return "waiting";
}
}  // namespace

CityConstructionWindow::CityConstructionWindow(InputDevice* Device,
                                               EventQueue* Inbox,
                                               int ThreadId)
    : Window("city_construction_window", {kLeft, kTop}, {kWidth, kHeight},
             ThreadId, "Construction", 1),
      CloseButton(
          "city_construction_close", "X",
          {kLeft + kWidth - kCloseInsetX, kTop + kCloseInsetY}, Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CloseCityConstructionCommand{});
          },
          Inbox, ThreadId),
      Bar("city_construction_scroll", {kLeft + kBoxInsetX, kTop + kBoxTop},
          {kBarWidth, kBoxHeight}, ThreadId),
      Thread(ThreadId),
      OverlayName(PlayerOverlayName(ThreadId)),
      BoxName("city_construction_box_" + std::to_string(ThreadId)) {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kBoxLeft, kTop + kBoxTop}, {kBoxWidth, kBoxHeight}, BoxName,
      Style.GroupColour(0), OverlayName, true));
  Parts.push_back(BoxName);
  const std::string Suffix = "_" + std::to_string(ThreadId);
  std::vector<float> Lefts;
  for (const Column& Each : kTable) Lefts.push_back(kBoxWidth * Each.Left);
  for (std::string& Rule : DrawTableRules(
           {BoxName, "city_construction_rules", Suffix, Lefts, kBoxWidth,
            kBoxHeight, kTextInsetY, Style.TextHeight * kRowSpacing,
            Fit() + 1})) {
    Parts.push_back(std::move(Rule));
  }
  for (std::size_t c = 0; c < kTable.size(); ++c) {
    Parts.push_back(std::string("city_construction_heading_") + kTable[c].Key +
                    Suffix);
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        BoxName, Parts.back(), kTable[c].Heading, "WHITE",
        {CellLeft(c), kTextInsetY}, {CellWidth(c), Style.TextHeight}));
  }
  Window.Carry({CloseButton.BoundedNames().front(),
                Bar.BoundedNames().front(), BoxName});
  Show(false);
}

std::size_t CityConstructionWindow::Fit() {
  // the headings take the box's first line
  return UiStyle::Game().LinesIn(kBoxHeight, kRowSpacing, kTextInsetY) - 1;
}

float CityConstructionWindow::MaxOffset() const {
  const std::size_t Count = Reports.size();
  return Count > Fit() ? static_cast<float>(Count - Fit()) : 0.f;
}

void CityConstructionWindow::EnsureLines(std::size_t Count) {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem& RS = RenderSystem::GetInstance();
  while (Lines.size() < Count) {
    const std::size_t At = Lines.size();
    // below the headings' line
    const float Top = kTextInsetY + Style.TextHeight * kRowSpacing *
                                        static_cast<float>(At + 1);
    std::array<std::string, kColumns> Cells;
    for (std::size_t c = 0; c < kTable.size(); ++c) {
      Cells[c] = "city_construction_" + std::to_string(At) + "_" +
                 kTable[c].Key + "_" + std::to_string(Thread);
      RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
          BoxName, Cells[c], "", "WHITE", {CellLeft(c), Top},
          {CellWidth(c), Style.TextHeight}));
    }
    Lines.push_back(Cells);
    ShowLine(At, false);
  }
}

void CityConstructionWindow::ShowConstruction(
    const std::vector<ConstructionReport>& Line) {
  Reports = Line;
  Refresh();
}

void CityConstructionWindow::Scroll(float Notches) {
  const std::size_t Before = FirstShown();
  Offset = std::clamp(Offset - Notches, 0.f, MaxOffset());
  if (FirstShown() != Before) Refresh();
}

void CityConstructionWindow::Refresh() {
  Offset = std::min(Offset, MaxOffset());
  const std::size_t First = FirstShown();
  const std::size_t Shows = std::min(Reports.size(), Fit());
  EnsureLines(Shows);
  for (std::size_t i = 0; i < Shows; ++i) {
    const std::size_t At = First + i;
    const ConstructionReport& Item = Reports[At];
    // a project's line says which kind it is
    SetText(Lines[i][0], std::to_string(At + 1) + ". " + Item.Label +
                             (Item.Project ? " (project)" : ""));
    SetText(Lines[i][1], Item.Payer);
    SetText(Lines[i][2], ProgressText(Item, At == 0));
  }
  Bar.Show(First, Shows, Reports.size());
  const std::size_t Before = Used;
  Used = Shows;
  for (std::size_t i = 0; i < Lines.size(); ++i) {
    // only lines that came or went change
    if ((i < Used) != (i < Before)) ShowLine(i, Shown && i < Used);
  }
}

void CityConstructionWindow::SetText(const std::string& Name,
                                     const std::string& Text) const {
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditTextEvent(
      Name, OverlayName, {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD", Text));
}

void CityConstructionWindow::ShowLine(std::size_t Index, bool Visible) const {
  for (const std::string& Cell : Lines[Index]) {
    RenderSystem::GetInstance().RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, Cell, Visible));
  }
}

void CityConstructionWindow::Show(bool Visible) {
  Window.ChangeVisibility(Visible);
  CloseButton.ChangeVisibility(Visible);
  Bar.ChangeVisibility(Visible);
  for (const std::string& Part : Parts) {
    RenderSystem::GetInstance().RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, Part, Visible));
  }
  for (std::size_t i = 0; i < Used; ++i) ShowLine(i, Visible);
  Shown = Visible;
}
