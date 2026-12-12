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
#include "ui/UIBackdrop.h"

// the city management tab's BUILDINGS button and the buildings window's X,
// pressed on the main thread, as they reach the instance's inbox
struct OpenCityBuildingsCommand {};
struct CloseCityBuildingsCommand {};
// the fund button of the buildings window's Building'th building, counted
// from 0. its building is looked up on the instance's thread (BuildingOn)
struct CityBuildingFundPressedCommand {
  std::size_t Building;
};
// and its buy button, which buys out its private owners
struct CityBuildingBuyPressedCommand {
  std::size_t Building;
};

// a city's buildings: a window in the middle of the viewport, closed by the
// X in its top right corner, holding a bordered box of the city's jobs
// filled out of all its buildings' places, a line for each building with
// its level, its filled out of its places, its profit a minute and the
// state's share of it, a button buying out its private owners and one
// funding a level of it, then an
// UNEMPLOYED section of each class's heads with no job and its wage
class CityBuildingsWindow {
 public:
  CityBuildingsWindow(InputDevice* Device, EventQueue* Inbox, int ThreadId);

  void Open() { Show(true); }
  void Close() { Show(false); }
  bool IsOpen() const { return Shown; }
  // the name of the Building'th building, if there is one to fund
  std::optional<std::string> BuildingOn(std::size_t Building) const;
  // and if it has private owners to buy out
  std::optional<std::string> BuildingToBuy(std::size_t Building) const;

  // the city's buildings, as CityBuildingsEvent sends them. kept up to date
  // whether the window is open or not
  void ShowBuildings(const CityBuildingsEvent& Buildings);

 private:
  // a line of the box: a label, its value in a column and its detail in
  // the next
  struct Line {
    std::string Label;
    std::string Value;
    std::string Detail;
  };
  // a building's fund and buy buttons, the building they are for, and
  // what they say
  struct Fund {
    std::unique_ptr<GenericButton> Button;
    std::unique_ptr<GenericButton> Buy;
    std::string Building;
    std::string Caption;
    std::string BuyCaption;
    bool Fundable = false;
    bool Buyable = false;
  };
  void Show(bool Visible);
  void ShowLine(const Line& Row, bool Visible) const;
  Line& LineFor(std::size_t Index);
  Fund& FundFor(std::size_t Index);
  void ShowFunds() const;
  void SetText(const std::string& Name, const std::string& Text) const;

  InputDevice* Device;
  EventQueue* Inbox;
  UIBackdrop Window;
  GenericButton CloseButton;
  int Thread;
  std::string OverlayName;
  std::string BoxName;
  std::vector<Line> Lines;
  std::vector<Fund> Funds;
  // the funds in use: the city's buildings
  std::size_t Funding = 0;
  // the lines in use: the total, the city's buildings, the unemployed
  // heading and a line per class
  std::size_t Used = 0;
  bool Shown = false;
};
