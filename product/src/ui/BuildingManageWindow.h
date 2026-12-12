// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/EventQueue.h"
#include "input/InputDevice.h"
#include "sim/InstanceInboxEvent.h"
#include "ui/GenericButton.h"
#include "ui/OverlayEvent.h"
#include "ui/UIBackdrop.h"

// the manage window's X, and its fund and buy buttons, pressed on the main
// thread, as they reach the instance's inbox. the building they act on is
// the one the window manages, looked up on the instance's thread
struct CloseCityBuildingManageCommand {};
struct CityBuildingFundPressedCommand {};
// buys out its private owners
struct CityBuildingBuyPressedCommand {};

// a building's figures as the buildings window and its manage window write
// them: "3 / 8", "+12/min"
std::string EmploymentText(const BuildingReport& Building);
std::string PerMinuteText(int32_t Coins);

// a building's owners as its ownership pie's slices, each in the next of the
// style's chart colours and labelled with its holder and share of it:
// "Nobles of Sargot (25%)"
std::vector<PieSlice> OwnershipSlices(const BuildingReport& Building);

// one building of a city, opened from its line of the buildings window and
// drawn over it: a small window titled with the building, closed by the X
// in its top right corner, with its level, employment, revenue and profit,
// a pie of who owns it, and buttons funding a level of it and buying out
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

  static constexpr std::size_t kLines = 4;

 private:
  void Show(bool Visible);
  void Refresh();
  void SetText(const std::string& Name, const std::string& Text) const;

  UIBackdrop Window;
  GenericButton CloseButton;
  GenericButton FundButton;
  GenericButton BuyButton;
  std::string OverlayName;
  std::string BoxName;
  std::string PieName;
  // each line's label and value
  std::array<std::array<std::string, 2>, kLines> Lines;
  BuildingReport Managed{"", 0, 0, 0, ""};
  // the pie's slices and the buttons' captions, as last set
  std::vector<PieSlice> PieSlices;
  std::string FundCaption;
  std::string BuyCaption;
  bool Shown = false;
};
