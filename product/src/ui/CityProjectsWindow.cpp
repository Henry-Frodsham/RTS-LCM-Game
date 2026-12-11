// Copyright (c) 2026 Henry Frodsham
#include "ui/CityProjectsWindow.h"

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
}  // namespace

CityProjectsWindow::CityProjectsWindow(InputDevice* Device, EventQueue* Inbox,
                                       int ThreadId)
    : Window("city_projects_window", {kLeft, kTop}, {kWidth, kHeight},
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

void CityProjectsWindow::Show(bool Visible) {
  Window.ChangeVisibility(Visible);
  CloseButton.ChangeVisibility(Visible);
  Shown = Visible;
}
