// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/EventQueue.h"
#include "input/InputDevice.h"
#include "sim/InstanceInboxEvent.h"
#include "ui/BuildingManageWindow.h"
#include "ui/GenericButton.h"
#include "ui/ScrollBar.h"
#include "ui/UIBackdrop.h"

// the city management tab's BUILDINGS button and the buildings window's X,
// pressed on the main thread, as they reach the instance's inbox
struct OpenCityBuildingsCommand {};
struct CloseCityBuildingsCommand {};
// the MANAGE button on the buildings window's Slot'th line shown, counted
// from 0. its building is looked up on the instance's thread (Manage), as
// the window is scrolled then
struct CityBuildingManagePressedCommand {
  std::size_t Slot;
};

// a city's buildings: a window titled Buildings in the middle of the
// viewport, closed by the X in its top right corner, holding a ruled table
// with a line for each building built, at level 1 or more: its level, its
// employment, its profit a minute (green or red by its sign), and a
// MANAGE button opening its manage window (BuildingManageWindow) over this
// one, and a CONSTRUCTION button at the top opening the construction window
// (CityConstructionWindow) in its place. lines past the table's bottom are reached by scrolling
class CityBuildingsWindow {
 public:
  CityBuildingsWindow(InputDevice* Device, EventQueue* Inbox, int ThreadId);

  void Open() { Show(true); }
  // and its manage window with it
  void Close() { Show(false); }
  bool IsOpen() const { return Shown; }
  // opens the manage window on the building on the Slot'th line shown, if
  // there is one
  void Manage(std::size_t Slot);
  void CloseManage() { Managing.Close(); }
  bool ManageOpen() const { return Managing.IsOpen(); }
  // the managed building to fund, or buy out, if that can be done
  std::optional<std::string> ToFund() const { return Managing.ToFund(); }
  std::optional<std::string> ToBuy() const { return Managing.ToBuy(); }
  std::optional<std::string> ToOpen() const { return Managing.ToOpen(); }
  // moves the lines shown by Notches, up for more than none: scroll wheel
  // notches, or a part of one
  void Scroll(float Notches);
  // the first line shown
  std::size_t FirstShown() const { return static_cast<std::size_t>(Offset); }

  // the city's buildings, as CityBuildingsEvent sends them. kept up to date
  // whether the window is open or not
  void ShowBuildings(const CityBuildingsEvent& Buildings);

  // the table's columns of text, before the MANAGE buttons'
  static constexpr std::size_t kColumns = 4;

 private:
  // a line's cells by column, then its MANAGE button
  struct Line {
    std::array<std::string, kColumns> Cells;
    std::unique_ptr<GenericButton> Button;
  };
  void Show(bool Visible);
  void ShowLine(const Line& Row, bool Visible) const;
  Line& LineFor(std::size_t Index);
  // shows the buildings from the first shown, a line each, as many as fit
  void Refresh();
  // and its colour, as OverlayEditTextEvent takes it
  void SetText(const std::string& Name, const std::string& Text,
               const std::string& Colour = "USE_OLD") const;
  // how many buildings' lines fit under the headings, and how far down the
  // buildings scroll before the last of them is shown
  static std::size_t Fit();
  float MaxOffset() const;

  InputDevice* Device;
  EventQueue* Inbox;
  UIBackdrop Window;
  GenericButton CloseButton;
  // at the top right, left of the X: opens the city's construction window
  GenericButton ConstructionButton;
  // down the box's left, beside its lines
  ScrollBar Bar;
  BuildingManageWindow Managing;
  int Thread;
  std::string OverlayName;
  std::string BoxName;
  // the box, its rules and its headings, shown and hidden with the window
  std::vector<std::string> Parts;
  // a line per building ever shown at once, the first Used of them in use
  std::vector<Line> Lines;
  std::size_t Used = 0;
  // the city's buildings built
  std::vector<BuildingReport> Reports;
  // how far down the lines are scrolled
  float Offset = 0.f;
  bool Shown = false;
};
