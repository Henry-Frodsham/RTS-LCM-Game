// Copyright (c) 2026 Henry Frodsham
#include "ui/CityProjectsWindow.h"

#include <SDL3/SDL.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayName.h"
#include "engine/ui/UiStyle.h"
#include "ui/ScreenLayout.h"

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
// the box the lines sit in: clear of the window's sides and bottom, its top
// below the X
constexpr float kBoxInsetX = 0.01f;
constexpr float kBoxTop = 0.055f;
constexpr float kBoxWidth = kWidth - 2.f * kBoxInsetX;
constexpr float kBoxHeight = kHeight - kBoxTop - kBoxInsetX;
// the first project line's middle, below the X, and the step to the next
constexpr float kFirstRow = 0.1f;
constexpr float kRowStep = 0.06f;
// a line's button, or its bar in the button's place, in from the window's
// sides, the bar leaving room at its right for a queue position
constexpr float kButtonInsetX = 0.025f;
constexpr float kNumberWidth = 0.05f;
}  // namespace

CityProjectsWindow::CityProjectsWindow(InputDevice* Device, EventQueue* Inbox,
                                       int ThreadId)
    : Device(Device),
      Inbox(Inbox),
      Thread(ThreadId),
      Window("city_projects_window", {kLeft, kTop}, {kWidth, kHeight},
             ThreadId, "Projects", 1),
      OverlayName(PlayerOverlayName(ThreadId)),
      BoxName("city_projects_box_" + std::to_string(ThreadId)),
      CloseButton(
          "city_projects_close", "X",
          {kLeft + kWidth - kCloseInsetX, kTop + kCloseInsetY}, Device,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CloseCityProjectsCommand{});
          },
          Inbox, ThreadId) {
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kBoxInsetX, kTop + kBoxTop}, {kBoxWidth, kBoxHeight}, BoxName,
      UiStyle::Game().GroupColour(0), OverlayName, true));
  Window.Carry({CloseButton.BoundedNames().front(), BoxName});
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
        [Held = Device, At](EventQueue& Queue, float, float) {
          const bool Shifted = Held != nullptr && Held->AdditiveHeld;
          Queue.Enqueue(CityProjectPressedCommand{At, Shifted});
        },
        Inbox, Thread, 0.f);
    Line.Bar = std::make_unique<GenericLoadingProgress>(
        "city_project_bar_" + Number,
        std::vector<float>{kLeft + kButtonInsetX, Middle - BarHeight * 0.5f},
        std::vector<float>{kWidth - 2.f * kButtonInsetX - kNumberWidth,
                           BarHeight},
        Device, Thread);
    // right of the bar, where the box's text is placed from the box's corner
    Line.Number = "city_project_number_" + Number + "_" +
                  std::to_string(Thread);
    RenderSystem::GetInstance().RenderQueue->Enqueue(
        OverlayAddTextToPanelEvent(
            BoxName, Line.Number, "", "WHITE",
            {kWidth - kBoxInsetX - kButtonInsetX - kNumberWidth +
                 kBoxInsetX * 0.5f,
             kFirstRow + kRowStep * static_cast<float>(At) - kBoxTop -
                 BarHeight * 0.5f},
            {kNumberWidth, BarHeight}));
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
    int32_t Percent, const std::vector<ResourceSpec>& Goods,
    const std::vector<int32_t>& Queued) {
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
    const auto Waiting = std::find(Queued.begin(), Queued.end(),
                                   static_cast<int32_t>(i));
    const int Place = Waiting == Queued.end()
                          ? 0
                          : static_cast<int>(Waiting - Queued.begin()) + 1;
    if (Line.Place != Place) {
      RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditTextEvent(
          Line.Number, OverlayName, {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD",
          Place > 0 ? "#" + std::to_string(Place) : ""));
    }
    if (Line.Building != Building || Line.Place != Place) {
      Line.Building = Building;
      Line.Place = Place;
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
  const bool Waiting = Line.Place > 0;
  Line.Button->ChangeVisibility(Visible && !Line.Building && !Waiting);
  Line.Bar->ChangeVisibility(Visible && (Line.Building || Waiting));
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, Line.Number,
                                   Visible && Waiting));
}

void CityProjectsWindow::Show(bool Visible) {
  Window.ChangeVisibility(Visible);
  CloseButton.ChangeVisibility(Visible);
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, BoxName, Visible));
  for (std::size_t i = 0; i < Used; ++i) {
    ShowRow(Rows[i], Visible);
  }
  Shown = Visible;
}
