// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <string>
#include <vector>

#include "engine/core/EventQueue.h"
#include "engine/input/InputDevice.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/OverlayEvent.h"
#include "engine/ui/UIBackdrop.h"
#include "sim/InstanceInboxEvent.h"

// the city management tab's POPULATION button and the population window's
// X, pressed on the main thread, as they reach the instance's inbox
struct OpenCityPopulationCommand {};
struct CloseCityPopulationCommand {};
// a press on a class's slice of the types pie, as it reaches the instance's
// inbox
struct CityPopulationClassPressedCommand {
  int32_t Class;
};

// a city's people: a window titled Population in the middle of the
// viewport, closed by the X in its top right corner, holding a ruled table
// with a line for each class: its heads, standard of living, income a
// minute, savings a head and the share of its basic needs met. under it a
// pie of the classes' heads, titled Types. pressing a class's slice of it
// brings up a second pie beside it: where that class is employed, or for a
// class that invests, its investments, by kind of building. and a third:
// where its income comes from, by kind of building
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
  static constexpr std::size_t kColumns = 6;

  // shows the pies of Class's spread and earnings (CityPopulationEvent::
  // Spread, Earnings), or none for a class that doesn't exist
  void SelectClass(int32_t Class);

 private:
  void Show(bool Visible);
  void SetText(const std::string& Name, const std::string& Text) const;
  void ShowSpread();
  void ShowEarnings();

  UIBackdrop Window;
  GenericButton CloseButton;
  std::string OverlayName;
  std::string BoxName;
  std::string PieName;
  std::vector<PieSlice> PieShown;
  // the second pie, of the selected class (-1 for none), and its title
  std::string SpreadName;
  std::string TypesTitleName;
  std::string SpreadTitleName;
  std::vector<PieSlice> SpreadShown;
  std::string SpreadTitleShown;
  // the third, of where the selected class's income comes from
  std::string EarningsName;
  std::string EarningsTitleName;
  std::vector<PieSlice> EarningsShown;
  std::string EarningsTitleShown;
  int32_t Selected = -1;
  // as the last CityPopulationEvent has them
  ClassCounts Invests{};
  std::array<std::vector<SpreadShare>, kSocialClassCount> Spread;
  std::array<std::vector<SpreadShare>, kSocialClassCount> Earnings;
  // the table's rules, shown and hidden with it
  std::vector<std::string> Rules;
  // each line's text names, the headings' first
  std::vector<std::array<std::string, kColumns>> Lines;
  bool Shown = false;
};
