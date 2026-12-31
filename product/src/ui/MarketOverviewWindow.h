// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "engine/core/EventQueue.h"
#include "engine/input/InputDevice.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/OverlayEvent.h"
#include "engine/ui/UIBackdrop.h"
#include "sim/CityResources.h"

// the overview window's X, pressed on the main thread, as it reaches the
// instance's inbox
struct CloseCityMarketOverviewCommand {};

// where a good's supply comes from, as pie slices: what the city makes
// itself, then each other city caravans are bringing it from. the city's
// supply is in hundredths a minute and a caravan's cargo in units, so a
// cargo counts as that many hundredths: the pie shows the make-up of what
// is supplied and on its way, not an exact rate
std::vector<PieSlice> SourceSlices(const MarketReport& Market,
                                   std::size_t Good);

// the line of what a city's market holds of a good: "In stock: 12"
std::string StockText(const MarketReport& Market, std::size_t Good);

// one good of a city's market, opened from its line of the market window and
// drawn over it: a small window titled with the good, closed by the X in its
// top right corner, with a pie of where the good is sourced from and how
// much of it is in stock
class MarketOverviewWindow {
 public:
  MarketOverviewWindow(InputDevice* Device, EventQueue* Inbox, int ThreadId);

  // opens it with Title, Slices and the Stock line
  void Open(const std::string& Title, std::vector<PieSlice> Slices,
            const std::string& Stock);
  // changes what an open one shows
  void Update(std::vector<PieSlice> Slices, const std::string& Stock);
  void Close() { Show(false); }
  bool IsOpen() const { return Shown; }

 private:
  void Show(bool Visible);

  UIBackdrop Window;
  GenericButton CloseButton;
  std::string OverlayName;
  std::string BoxName;
  std::string PieName;
  std::string HeadingName;
  std::string StockName;
  // the slices as last set
  std::vector<PieSlice> Last;
  std::string LastStock;
  bool Shown = false;
};
