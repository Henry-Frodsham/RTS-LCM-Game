// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include "core/EventQueue.h"
#include "input/InputDevice.h"
#include "sim/InstanceInboxEvent.h"
#include "ui/GenericButton.h"
#include "ui/UIBackdrop.h"

// the city management tab's BUILDINGS button and the buildings window's X,
// pressed on the main thread, as they reach the instance's inbox
struct OpenCityBuildingsCommand {};
struct CloseCityBuildingsCommand {};

// a city's buildings: a window in the middle of the viewport, closed by the
// X in its top right corner, holding a bordered box of the city's jobs
// filled out of all its buildings' places, a line for each building with
// its level and its filled out of its places, then an UNEMPLOYED section of
// each class's heads with no job
class CityBuildingsWindow {
 public:
  CityBuildingsWindow(InputDevice* Device, EventQueue* Inbox, int ThreadId);

  void Open() { Show(true); }
  void Close() { Show(false); }
  bool IsOpen() const { return Shown; }

  // the city's buildings, as CityBuildingsEvent sends them. kept up to date
  // whether the window is open or not
  void ShowBuildings(const CityBuildingsEvent& Buildings);

 private:
  // a line of the box: a label, and its value in a column
  struct Line {
    std::string Label;
    std::string Value;
  };
  void Show(bool Visible);
  void ShowLine(const Line& Row, bool Visible) const;
  Line& LineFor(std::size_t Index);
  void SetText(const std::string& Name, const std::string& Text) const;

  UIBackdrop Window;
  GenericButton CloseButton;
  int Thread;
  std::string OverlayName;
  std::string BoxName;
  std::vector<Line> Lines;
  // the lines in use: the total, the city's buildings, the unemployed
  // heading and a line per class
  std::size_t Used = 0;
  bool Shown = false;
};
