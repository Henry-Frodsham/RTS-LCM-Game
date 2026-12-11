// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>

#include "core/EventQueue.h"
#include "input/InputDevice.h"
#include "ui/GenericButton.h"
#include "ui/UIBackdrop.h"

// the city management tab's PROJECTS button and the projects window's X,
// pressed on the main thread, as they reach the instance's inbox
struct OpenCityProjectsCommand {};
struct CloseCityProjectsCommand {};

// a city's projects: a window in the middle of the viewport, closed by the X
// in its top right corner. nothing in it yet
class CityProjectsWindow {
 public:
  CityProjectsWindow(InputDevice* Device, EventQueue* Inbox, int ThreadId);

  void Open() { Show(true); }
  void Close() { Show(false); }
  bool IsOpen() const { return Shown; }

 private:
  void Show(bool Visible);

  UIBackdrop Window;
  GenericButton CloseButton;
  bool Shown = false;
};
