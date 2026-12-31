// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "engine/core/EventQueue.h"
#include "engine/input/InputDevice.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/OverlayEvent.h"
#include "engine/ui/UIBackdrop.h"
#include "sim/InstanceInboxEvent.h"

// the manage window's X, and its fund and buy buttons, pressed on the main
// thread, as they reach the instance's inbox. the building they act on is
// the one the window manages, looked up on the instance's thread
struct CloseCityBuildingManageCommand {};
struct CityBuildingFundPressedCommand {};
// opens a level of it to investors, who fund it as they do any other
struct CityBuildingOpenPressedCommand {};
// buys out its private owners
struct CityBuildingBuyPressedCommand {};

// a building's figures as the buildings window and its manage window write
// them: "3 / 8", "+12/min"
std::string EmploymentText(const BuildingReport& Building);
// Sign puts a + before a gain: revenue, which is never a loss, goes without
std::string PerMinuteText(int32_t Coins, bool Sign = true);

// pie slices of Parts, each in the next of the style's chart colours and
// labelled with its name and percent of the total: "Wages (25%)". parts of
// nothing or below are left out
std::vector<PieSlice> PercentSlices(
    const std::vector<std::pair<std::string, int64_t>>& Parts);

// a building's owners as its ownership pie's slices, each in the next of the
// style's chart colours and labelled with its holder and share of it:
// "Nobles of Sargot (25%)"
std::vector<PieSlice> OwnershipSlices(const BuildingReport& Building);

// what a building's revenue is spent on as slices: its inputs, its upkeep
// and its wages. the profit is what is left of it
std::vector<PieSlice> CostSlices(const BuildingReport& Building);

// one building of a city, opened from its line of the buildings window and
// drawn over it: a small window titled with the building, closed by the X
// in its top right corner, with its level, employment, revenue and profit,
// a pie of who owns it and one of what its revenue is spent on, and buttons
// funding a level of it and buying out
// its private owners, each shown only while it can be done
class BuildingManageWindow {
 public:
  BuildingManageWindow(InputDevice* Device, EventQueue* Inbox, int ThreadId);

  // opens it on Building
  void Open(const BuildingReport& Building);
  void Close() { Show(false); }
  bool IsOpen() const { return Shown; }
  // the building it manages, as it last was. kept up to date while it is
  // open: a report without it, or with it unbuilt, closes it
  const BuildingReport& Building() const { return Managed; }
  void Update(const std::vector<BuildingReport>& Buildings);

  // the building to fund, or buy out, if it is open and that can be done
  std::optional<std::string> ToFund() const;
  std::optional<std::string> ToBuy() const;
  // the building to open a level of to investors, if it is open and has room
  std::optional<std::string> ToOpen() const { return ToFund(); }

  static constexpr std::size_t kLines = 4;

 private:
  void Show(bool Visible);
  void Refresh();
  void SetText(const std::string& Name, const std::string& Text,
               const std::string& Colour = "USE_OLD") const;
  // sets Pie to Slices if they aren't its slices already, Last
  void SetPie(const std::string& Pie, std::vector<PieSlice> Slices,
              std::vector<PieSlice>* Last) const;

  UIBackdrop Window;
  GenericButton CloseButton;
  GenericButton FundButton;
  GenericButton OpenButton;
  GenericButton BuyButton;
  std::string OverlayName;
  std::string BoxName;
  std::string OwnershipName;
  std::string CostsName;
  // each pie's title, in the box
  std::array<std::string, 2> TitleNames;
  // each line's label and value
  std::array<std::array<std::string, 2>, kLines> Lines;
  BuildingReport Managed{"", 0, 0, 0, ""};
  // the pies' slices and the buttons' captions, as last set
  std::vector<PieSlice> OwnershipShown;
  std::vector<PieSlice> CostsShown;
  std::string FundCaption;
  std::string BuyCaption;
  bool Shown = false;
};
