// Copyright (c) 2026 Henry Frodsham
#include "ui/CityProjectsWindow.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "ui/UiStyle.h"

namespace {
// the window's top left and size in the viewport's 0-1 space, centred
// right of the city management tab
constexpr float kWidth = 0.4f;
constexpr float kHeight = 0.6f;
constexpr float kLeft = kWindowsCentreX - kWidth * 0.5f;
constexpr float kTop = 0.5f - kHeight * 0.5f;
// the X's centre, in from the window's top right corner
constexpr float kCloseInsetX = 0.015f;
constexpr float kCloseInsetY = 0.03f;
// the first project line's middle, below the X, and the step to the next
constexpr float kFirstRow = 0.09f;
constexpr float kRowStep = 0.06f;
// a line's button, or its bar in the button's place, in from the window's
// sides
constexpr float kButtonInsetX = 0.015f;
}  // namespace

CityProjectsWindow::CityProjectsWindow(InputDevice* Device, EventQueue* Inbox,
                                       int ThreadId)
    : Device(Device),
      Inbox(Inbox),
      Thread(ThreadId),
      Window("city_projects_window", {kLeft, kTop}, {kWidth, kHeight},
             ThreadId, "Projects", 1),
      CloseButton(
          "city_projects_close", "X",
          {kLeft + kWidth - kCloseInsetX, kTop + kCloseInsetY}, Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CloseCityProjectsCommand{});
          },
          Inbox, ThreadId) {
  Window.Carry(CloseButton.BoundedNames());
  Show(false);
}

CityProjectsWindow::Row& CityProjectsWindow::RowFor(std::size_t Index) {
  while (Rows.size() <= Index) {
    const std::string Number = std::to_string(Rows.size());
    const float Middle = kTop + kFirstRow + kRowStep * Rows.size();
    const float BarHeight = UiStyle::Game().TextHeight;
    Row Line;
    const std::size_t At = Rows.size();
    Line.Button = std::make_unique<GenericButton>(
        "city_project_" + Number, "",
        std::vector<float>{kLeft + kButtonInsetX, Middle}, Device,
        [At](EventQueue& Queue, float, float) {
          Queue.Enqueue(CityProjectPressedCommand{At});
        },
        Inbox, Thread, 0.f);
    Line.Bar = std::make_unique<GenericLoadingProgress>(
        "city_project_bar_" + Number,
        std::vector<float>{kLeft + kButtonInsetX, Middle - BarHeight * 0.5f},
        std::vector<float>{kWidth - 2.f * kButtonInsetX, BarHeight},
        Device, Thread);
    std::vector<std::string> Carried = Line.Button->BoundedNames();
    for (std::string& Name : Line.Bar->BoundedNames()) {
      Carried.push_back(std::move(Name));
    }
    Window.Carry(std::move(Carried));
    Rows.push_back(std::move(Line));
    ShowRow(Rows.back(), false);
  }
  return Rows[Index];
}

std::optional<std::string> CityProjectsWindow::ProjectOn(
    std::size_t Line) const {
  if (Line >= Used) return std::nullopt;
  return Rows[Line].Project;
}

namespace {
// Project's label, then what it costs and the construction it takes:
// "BUILD HOUSING (150, 40 pts)"
std::string CaptionOf(const CityProjectSpec& Project,
                      const std::vector<ResourceSpec>& Goods) {
  std::vector<std::string> Parts;
  if (Project.Cost > 0) Parts.push_back(std::to_string(Project.Cost));
  if (Project.Points > 0) {
    Parts.push_back(std::to_string(Project.Points) + " pts");
  }
  std::string Caption = Project.Label;
  for (std::size_t p = 0; p < Parts.size(); ++p) {
    Caption += (p == 0 ? " (" : ", ") + Parts[p];
  }
  return Parts.empty() ? Caption : Caption + ")";
}
}  // namespace

void CityProjectsWindow::ShowProjects(
    const std::vector<CityProjectSpec>& Projects, int32_t Active,
    int32_t Percent, const std::vector<ResourceSpec>& Goods) {
  for (std::size_t i = 0; i < Projects.size(); ++i) {
    Row& Line = RowFor(i);
    Line.Project = Projects[i].Name;
    const std::string Caption = CaptionOf(Projects[i], Goods);
    if (Line.Caption != Caption) {
      Line.Caption = Caption;
      Line.Button->SetText(Caption);
    }
    const bool Building = static_cast<int32_t>(i) == Active;
    Line.Bar->SetProgress(Building ? static_cast<float>(Percent) / 100.f
                                   : 0.f);
    if (Line.Building != Building) {
      Line.Building = Building;
      if (Shown && i < Used) ShowRow(Line, true);
    }
  }
  const std::size_t Before = Used;
  Used = Projects.size();
  for (std::size_t i = 0; i < Rows.size(); ++i) {
    // only lines that came or went change
    if ((i < Used) != (i < Before)) ShowRow(Rows[i], Shown && i < Used);
  }
}

void CityProjectsWindow::ShowRow(const Row& Line, bool Visible) const {
  Line.Button->ChangeVisibility(Visible && !Line.Building);
  Line.Bar->ChangeVisibility(Visible && Line.Building);
}

void CityProjectsWindow::Show(bool Visible) {
  Window.ChangeVisibility(Visible);
  CloseButton.ChangeVisibility(Visible);
  for (std::size_t i = 0; i < Used; ++i) {
    ShowRow(Rows[i], Visible);
  }
  Shown = Visible;
}
