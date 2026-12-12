// Copyright (c) 2026 Henry Frodsham
#include "ui/CityBuildingsWindow.h"

#include <string>
#include <utility>
#include <vector>

#include "render/RenderSystem.h"
#include "ui/UiStyle.h"

namespace {
// the window's top left and size, centred in the viewport's 0-1 space
constexpr float kWidth = 0.5f;
constexpr float kHeight = 0.7f;
constexpr float kLeft = 0.5f - kWidth * 0.5f;
constexpr float kTop = 0.5f - kHeight * 0.5f;
// the X's centre, in from the window's top right corner
constexpr float kCloseInsetX = 0.015f;
constexpr float kCloseInsetY = 0.03f;
// the box: clear of the window's sides, its top below the X, to its bottom.
// its text clear of the box, as on the market window
constexpr float kBoxInsetX = 0.01f;
constexpr float kBoxTop = 0.06f;
constexpr float kBoxWidth = kWidth - 2.f * kBoxInsetX;
constexpr float kTextInsetX = 0.008f;
constexpr float kTextInsetY = 0.012f;
// a line's height, in text heights
constexpr float kRowSpacing = 1.5f;
// where across the box values start, and how wide they are
constexpr float kValueLeft = kBoxWidth * 0.55f;
constexpr float kValueWidth = 0.12f;

std::string OutOf(int32_t Filled, int32_t Of) {
  return std::to_string(Filled) + " / " + std::to_string(Of);
}
}  // namespace

CityBuildingsWindow::CityBuildingsWindow(InputDevice* Device, EventQueue* Inbox,
                                         int ThreadId)
    : Window("city_buildings_window", {kLeft, kTop}, {kWidth, kHeight},
             ThreadId),
      CloseButton(
          "city_buildings_close", "X",
          {kLeft + kWidth - kCloseInsetX, kTop + kCloseInsetY}, Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CloseCityBuildingsCommand{});
          },
          Inbox, ThreadId),
      Thread(ThreadId),
      OverlayName("UI_Overlay_" + std::to_string(ThreadId)),
      BoxName("city_buildings_box_" + std::to_string(ThreadId)) {
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kBoxInsetX, kTop + kBoxTop},
      {kBoxWidth, kHeight - kBoxTop - kBoxInsetX}, BoxName,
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
    Line Row{Base + "_label" + Suffix, Base + Suffix};
    RenderSystem& RS = RenderSystem::GetInstance();
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        BoxName, Row.Label, "", "WHITE", {kTextInsetX, Top},
        {kValueLeft - 2.f * kTextInsetX, Style.TextHeight}));
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent(
        BoxName, Row.Value, "", "WHITE", {kValueLeft, Top},
        {kValueWidth, Style.TextHeight}));
    Lines.push_back(Row);
    ShowLine(Lines.back(), false);
  }
  return Lines[Index];
}

void CityBuildingsWindow::ShowBuildings(const CityBuildingsEvent& Buildings) {
  // every line's label and value, in order
  std::vector<std::pair<std::string, std::string>> Rows;
  int32_t Filled = 0;
  int32_t Places = 0;
  for (const BuildingReport& Building : Buildings.Buildings) {
    Filled += Building.Filled;
    Places += Building.Places;
  }
  Rows.push_back({"Jobs", OutOf(Filled, Places)});
  for (const BuildingReport& Building : Buildings.Buildings) {
    Rows.push_back({Building.Label + " (level " +
                        std::to_string(Building.Level) + ")",
                    OutOf(Building.Filled, Building.Places)});
  }
  int32_t Idle = 0;
  for (const int32_t Heads : Buildings.Idle) Idle += Heads;
  Rows.push_back({"UNEMPLOYED", std::to_string(Idle)});
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    Rows.push_back(
        {kSocialClassNames[c].Label, std::to_string(Buildings.Idle[c])});
  }

  for (std::size_t i = 0; i < Rows.size(); ++i) {
    const Line& Row = LineFor(i);
    SetText(Row.Label, Rows[i].first);
    SetText(Row.Value, Rows[i].second);
  }
  const std::size_t Before = Used;
  Used = Rows.size();
  for (std::size_t i = 0; i < Lines.size(); ++i) {
    // only lines that came or went change
    if ((i < Used) != (i < Before)) ShowLine(Lines[i], Shown && i < Used);
  }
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
}

void CityBuildingsWindow::Show(bool Visible) {
  Window.ChangeVisibility(Visible);
  CloseButton.ChangeVisibility(Visible);
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, BoxName, Visible));
  for (std::size_t i = 0; i < Used; ++i) {
    ShowLine(Lines[i], Visible);
  }
  Shown = Visible;
}
