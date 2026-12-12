// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <string>
#include <vector>

#include "core/EventQueue.h"
#include "input/InputDevice.h"
#include "sim/InstanceInboxEvent.h"
#include "ui/GenericButton.h"
#include "ui/UIBackdrop.h"

// the city management tab's POPULATION button and the population window's
// X, pressed on the main thread, as they reach the instance's inbox
struct OpenCityPopulationCommand {};
struct CloseCityPopulationCommand {};

// a city's people: a window titled Population in the middle of the
// viewport, closed by the X in its top right corner, holding a ruled table
// with a line for each class: its heads, standard of living, income a
// minute and savings a head
class CityPopulationWindow {
 public:
  CityPopulationWindow(InputDevice* Device, EventQueue* Inbox, int ThreadId);

  void Open() { Show(true); }
  void Close() { Show(false); }
  bool IsOpen() const { return Shown; }

  // the city's people, as CityPopulationEvent sends them. kept up to date
  // whether the window is open or not
  void ShowPopulation(const CityPopulationEvent& People);

  // the table's columns: the class, then its figures
  static constexpr std::size_t kColumns = 5;

 private:
  void Show(bool Visible);
  void SetText(const std::string& Name, const std::string& Text) const;

  UIBackdrop Window;
  GenericButton CloseButton;
  std::string OverlayName;
  std::string BoxName;
  // the table's rules, shown and hidden with it
  std::vector<std::string> Rules;
  // each line's text names, the headings' first
  std::vector<std::array<std::string, kColumns>> Lines;
  bool Shown = false;
};
