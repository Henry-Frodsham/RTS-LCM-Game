// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <cstddef>
#include <string>
#include <vector>

#include "engine/core/EventQueue.h"
#include "engine/input/InputDevice.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/ScrollBar.h"
#include "engine/ui/UIBackdrop.h"
#include "sim/InstanceInboxEvent.h"

// the city management tab's CONSTRUCTION button and the construction window's
// X, pressed on the main thread, as they reach the instance's inbox
struct OpenCityConstructionCommand {};
struct CloseCityConstructionCommand {};

// a city's construction: a window titled Construction in the middle of the
// viewport, closed by the X in its top right corner, holding a ruled table
// with a line for what the city is building and each thing waiting, in the
// order they will be built: what it is, who pays for it, and how far it is.
// lines past the table's bottom are reached by scrolling
class CityConstructionWindow {
 public:
  CityConstructionWindow(InputDevice* Device, EventQueue* Inbox, int ThreadId);

  void Open() { Show(true); }
  void Close() { Show(false); }
  bool IsOpen() const { return Shown; }

  // what the city is building, as CityBuildingsEvent sends it. kept up to
  // date whether the window is open or not
  void ShowConstruction(const std::vector<ConstructionReport>& Line);
  // moves the lines shown by Notches, up for more than none
  void Scroll(float Notches);
  // the first line shown, counted in the city's construction line
  std::size_t FirstShown() const { return static_cast<std::size_t>(Offset); }

  static constexpr std::size_t kColumns = 3;

 private:
  void Show(bool Visible);
  void ShowLine(std::size_t Index, bool Visible) const;
  void EnsureLines(std::size_t Count);
  void SetText(const std::string& Name, const std::string& Text) const;
  // shows the lines from the first shown, as many as fit
  void Refresh();
  static std::size_t Fit();
  float MaxOffset() const;

  UIBackdrop Window;
  GenericButton CloseButton;
  // down the box's left, beside the lines
  ScrollBar Bar;
  int Thread;
  std::string OverlayName;
  std::string BoxName;
  // the box, its rules and its headings, shown and hidden with the window
  std::vector<std::string> Parts;
  // each line's cells by column
  std::vector<std::array<std::string, kColumns>> Lines;
  std::size_t Used = 0;
  std::vector<ConstructionReport> Reports;
  // how far down the lines are scrolled
  float Offset = 0.f;
  bool Shown = false;
};
