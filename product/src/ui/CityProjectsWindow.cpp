// Copyright (c) 2026 Henry Frodsham
#include "ui/CityProjectsWindow.h"

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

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
// the first project line's middle, below the X, and the step to the next
constexpr float kFirstRow = 0.09f;
constexpr float kRowStep = 0.06f;
// buttons sit in from the window's left; bars fill the right half, in from
// its right edge
constexpr float kButtonInsetX = 0.015f;
constexpr float kBarLeft = 0.5f;
constexpr float kBarInsetX = 0.015f;
}  // namespace

CityProjectsWindow::CityProjectsWindow(InputDevice* Device, EventQueue* Inbox,
                                       int ThreadId)
    : Device(Device),
      Inbox(Inbox),
      Thread(ThreadId),
      Window("city_projects_window", {kLeft, kTop}, {kWidth, kHeight},
             ThreadId),
      CloseButton(
          "city_projects_close", "X",
          {kLeft + kWidth - kCloseInsetX, kTop + kCloseInsetY}, Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CloseCityProjectsCommand{});
          },
          Inbox, ThreadId) {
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
        std::vector<float>{kLeft + kWidth * kBarLeft,
                           Middle - BarHeight * 0.5f},
        std::vector<float>{kWidth * (1.f - kBarLeft) - kBarInsetX,
                           BarHeight},
        Device, Thread);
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

void CityProjectsWindow::ShowProjects(
    const std::vector<CityProjectSpec>& Projects, int32_t Active,
    int32_t Percent) {
  for (std::size_t i = 0; i < Projects.size(); ++i) {
    Row& Line = RowFor(i);
    if (Line.Project != Projects[i].Name) {
      Line.Project = Projects[i].Name;
      Line.Button->SetText(Projects[i].Label);
    }
    Line.Bar->SetProgress(static_cast<int32_t>(i) == Active
                              ? static_cast<float>(Percent) / 100.f
                              : 0.f);
  }
  const std::size_t Before = Used;
  Used = Projects.size();
  for (std::size_t i = 0; i < Rows.size(); ++i) {
    // only lines that came or went change
    if ((i < Used) != (i < Before)) ShowRow(Rows[i], Shown && i < Used);
  }
}

void CityProjectsWindow::ShowRow(const Row& Line, bool Visible) const {
  Line.Button->ChangeVisibility(Visible);
  Line.Bar->ChangeVisibility(Visible);
}

void CityProjectsWindow::Show(bool Visible) {
  Window.ChangeVisibility(Visible);
  CloseButton.ChangeVisibility(Visible);
  for (std::size_t i = 0; i < Used; ++i) {
    ShowRow(Rows[i], Visible);
  }
  Shown = Visible;
}
