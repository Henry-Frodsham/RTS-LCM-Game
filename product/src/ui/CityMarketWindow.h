// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <memory>
#include <string>
#include <vector>

#include "engine/core/EventQueue.h"
#include "engine/input/InputDevice.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/ScrollBar.h"
#include "engine/ui/UIBackdrop.h"
#include "engine/ui/UITextEntry.h"
#include "sim/CityResources.h"
#include "ui/MarketListing.h"

// the city management tab's MARKET button and the market window's X,
// pressed on the main thread, as they reach the instance's inbox
struct OpenCityMarketCommand {};
struct CloseCityMarketCommand {};
// the search box changing, likewise
struct CityMarketSearchCommand {
  std::string Text;
};

// a city's market: a window titled Market in the middle of the viewport,
// closed by the X in its top right corner. across its top, a box to search
// the goods' names in. below, a ruled table with a heading line, then a line
// for each good listed with its price, a graph of how the price has gone, its
// net a minute of supply and demand (green above none, red below) and its
// stock. goods past the box's bottom are reached by scrolling
// (docs/CityEconomy.md)
class CityMarketWindow {
 public:
  CityMarketWindow(InputDevice* Device, EventQueue* Inbox, int ThreadId);

  void Open() { Show(true); }
  void Close() { Show(false); }
  bool IsOpen() const { return Shown; }

  // the city's market, as CityResourcesEvent sends it. kept up to date
  // whether the window is open or not
  void ShowMarket(const MarketReport& Report);
  // moves the goods shown by Notches lines, up for more than none: scroll
  // wheel notches, or a part of one
  void Scroll(float Notches);
  // the first line shown, counted in the goods listed
  std::size_t FirstShown() const { return static_cast<std::size_t>(Offset); }
  // lists the goods with Search in their names, scrolled back to the top
  void SetSearch(const std::string& Search);

  // the table's columns
  static constexpr std::size_t kColumns = 5;

 private:
  // a line's cells, by column: the good's name, its price, the graph's name,
  // its net and its stock
  struct Line {
    std::array<std::string, kColumns> Cells;
    // what its graph was last given
    std::vector<int32_t> Trend;
    std::string TrendColour;
  };

  void Show(bool Visible);
  void ShowLine(const Line& Row, bool Visible) const;
  // the Index'th line down, added if there is none yet
  const Line& LineFor(std::size_t Index);
  // lists the goods, then shows from the first shown, a line each, as many as
  // fit
  void Refresh();
  // how many goods' lines fit in the box, and how far down the goods
  // scroll before the last of them is shown
  static std::size_t Fit();
  float MaxOffset() const;
  // and its colour, as OverlayEditTextEvent takes it
  void SetText(const std::string& Name, const std::string& Text,
               const std::string& Colour = "USE_OLD") const;

  InputDevice* Device;
  EventQueue* Inbox;
  UIBackdrop Window;
  GenericButton CloseButton;
  // down the box's left, beside the goods
  ScrollBar Bar;
  std::string OverlayName;
  std::string StockName;
  int Thread;
  std::unique_ptr<UITextEntry> SearchBox;
  // the stock box, its rules and its heading line, shown and hidden with the
  // window
  std::vector<std::string> Parts;
  // a line per good ever shown at once, the first Used of them in use
  std::vector<Line> Lines;
  std::size_t Used = 0;
  MarketReport Market;
  PriceHistory Prices;
  // the goods listed, by index in Market, as searched
  std::vector<std::size_t> Listed;
  std::string Searching;
  // how far down the goods are scrolled, in lines
  float Offset = 0.f;
  bool Shown = false;
};
