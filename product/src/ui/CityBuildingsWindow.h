// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/EventQueue.h"
#include "input/InputDevice.h"
#include "sim/InstanceInboxEvent.h"
#include "ui/GenericButton.h"
#include "ui/ScrollBar.h"
#include "ui/UIBackdrop.h"

// the city management tab's BUILDINGS button and the buildings window's X,
// pressed on the main thread, as they reach the instance's inbox
struct OpenCityBuildingsCommand {};
struct CloseCityBuildingsCommand {};
// the fund button beside the buildings window's Slot'th building line
// shown, counted from 0. its building is looked up on the instance's thread
// (BuildingOn), as the window is scrolled then
struct CityBuildingFundPressedCommand {
  std::size_t Slot;
};
// and its buy button, which buys out its private owners
struct CityBuildingBuyPressedCommand {
  std::size_t Slot;
};

// a city's buildings: a window in the middle of the viewport, closed by the
// X in its top right corner, holding a bordered box of the city's jobs
// filled out of all its buildings' places, a line for each building with
// its level, its filled out of its places, its profit a minute and the
// state's share of it, a button buying out its private owners and one
// funding a level of it, then an
// UNEMPLOYED section of each class's heads with no job and its wage. lines
// past the box's bottom are reached by scrolling
class CityBuildingsWindow {
 public:
  CityBuildingsWindow(InputDevice* Device, EventQueue* Inbox, int ThreadId);

  void Open() { Show(true); }
  void Close() { Show(false); }
  bool IsOpen() const { return Shown; }
  // the name of the building beside the Slot'th fund button, if there is
  // one to fund
  std::optional<std::string> BuildingOn(std::size_t Slot) const;
  // and if it has private owners to buy out
  std::optional<std::string> BuildingToBuy(std::size_t Slot) const;
  // moves the lines shown by Notches, up for more than none: scroll wheel
  // notches, or a part of one
  void Scroll(float Notches);
  // the first line shown
  std::size_t FirstShown() const { return static_cast<std::size_t>(Offset); }

  // the city's buildings, as CityBuildingsEvent sends them. kept up to date
  // whether the window is open or not
  void ShowBuildings(const CityBuildingsEvent& Buildings);

 private:
  // a line of the box: a label, its value in a column and its detail in
  // the next. the names of its widgets, or what they say
  struct Line {
    std::string Label;
    std::string Value;
    std::string Detail;
  };
  // the fund and buy buttons beside a line, and what they say
  struct Fund {
    std::unique_ptr<GenericButton> Button;
    std::unique_ptr<GenericButton> Buy;
    std::string Caption;
    std::string BuyCaption;
  };
  void Show(bool Visible);
  void ShowLine(const Line& Row, bool Visible) const;
  Line& LineFor(std::size_t Index);
  Fund& FundFor(std::size_t Index);
  // shows the rows from the first shown, a line each, as many as fit
  void Refresh();
  // the building beside the Slot'th fund and buy buttons, if any
  const BuildingReport* BuildingAt(std::size_t Slot) const;
  void ShowFunds();
  void SetText(const std::string& Name, const std::string& Text) const;
  // how many lines fit in the box, and how far down the rows scroll before
  // the last of them is shown
  static std::size_t Fit();
  float MaxOffset() const;

  InputDevice* Device;
  EventQueue* Inbox;
  UIBackdrop Window;
  GenericButton CloseButton;
  // down the box's left, beside its lines
  ScrollBar Bar;
  int Thread;
  std::string OverlayName;
  std::string BoxName;
  std::vector<Line> Lines;
  std::vector<Fund> Funds;
  // every line's text: the total, the city's buildings, the unemployed
  // heading and a line per class
  std::vector<Line> Rows;
  // the city's buildings, the second row on
  std::vector<BuildingReport> Reports;
  // the lines in use
  std::size_t Used = 0;
  // how far down the rows are scrolled, in lines
  float Offset = 0.f;
  bool Shown = false;
};
