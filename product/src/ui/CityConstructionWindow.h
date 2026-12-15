// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <cstddef>
#include <string>
#include <vector>

#include "core/EventQueue.h"
#include "input/InputDevice.h"
#include "sim/InstanceInboxEvent.h"
#include "ui/GenericButton.h"
#include "ui/UIBackdrop.h"

// the city management tab's CONSTRUCTION button and the construction window's
// X, pressed on the main thread, as they reach the instance's inbox
struct OpenCityConstructionCommand {};
struct CloseCityConstructionCommand {};

// a city's construction: a window titled Construction in the middle of the
// viewport, closed by the X in its top right corner, holding a ruled table
// with a line for what the city is building and each thing waiting, in the
// order they will be built: what it is, who pays for it, and how far it is
class CityConstructionWindow {
 public:
  CityConstructionWindow(InputDevice* Device, EventQueue* Inbox, int ThreadId);

  void Open() { Show(true); }
  void Close() { Show(false); }
  bool IsOpen() const { return Shown; }

  // what the city is building, as CityBuildingsEvent sends it. kept up to
  // date whether the window is open or not. lines past the table's bottom
  // are left out
  void ShowConstruction(const std::vector<ConstructionReport>& Line);

  static constexpr std::size_t kColumns = 3;

 private:
  void Show(bool Visible);
  void ShowLine(std::size_t Index, bool Visible) const;
  void EnsureLines(std::size_t Count);
  void SetText(const std::string& Name, const std::string& Text) const;
  static std::size_t Fit();

  UIBackdrop Window;
  GenericButton CloseButton;
  int Thread;
  std::string OverlayName;
  std::string BoxName;
  // the box, its rules and its headings, shown and hidden with the window
  std::vector<std::string> Parts;
  // each line's cells by column
  std::vector<std::array<std::string, kColumns>> Lines;
  std::size_t Used = 0;
  bool Shown = false;
};
