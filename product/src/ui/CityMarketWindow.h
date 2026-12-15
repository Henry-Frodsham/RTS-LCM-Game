// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <memory>
#include <string>
#include <vector>

#include "core/EventQueue.h"
#include "input/InputDevice.h"
#include "sim/CityResources.h"
#include "ui/GenericButton.h"
#include "ui/MarketListing.h"
#include "ui/MarketOverviewWindow.h"
#include "ui/ScrollBar.h"
#include "ui/UIBackdrop.h"
#include "ui/UITextEntry.h"

// the city management tab's MARKET button and the market window's X,
// pressed on the main thread, as they reach the instance's inbox
struct OpenCityMarketCommand {};
struct CloseCityMarketCommand {};
// the OVERVIEW button on the market window's Slot'th line shown, counted
// from 0. its good is looked up on the instance's thread (Overview), as the
// window is scrolled then
struct CityMarketOverviewPressedCommand {
  std::size_t Slot;
};
// a filter chip, the NET heading, and the search box changing, likewise
struct CityMarketFilterPressedCommand {
  MarketFilter Filter;
};
struct CityMarketSortPressedCommand {};
struct CityMarketSearchCommand {
  std::string Text;
};

// a city's market: a window titled Market in the middle of the viewport,
// closed by the X in its top right corner. across its top, a chip for each
// filter (All, Short, Surplus) with the goods it lets through, and a box to
// search the goods' names in. below, a ruled table with a heading line, then
// a line for each good listed with its price, a graph of how the price has
// gone, its net a minute of supply and demand (green above none, red below)
// and its stock, and an OVERVIEW button opening a pie of where the good is
// sourced from (MarketOverviewWindow) over this window. the NET heading
// sorts the goods by net, and pressing it again reverses that, and again
// puts them back in the catalogue's order. goods past the box's bottom are
// reached by scrolling (docs/CityEconomy.md)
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
  // opens the overview of the good on the Slot'th line shown, if there is one
  void Overview(std::size_t Slot);
  void CloseOverview() { Viewing.Close(); }
  bool OverviewOpen() const { return Viewing.IsOpen(); }

  // lists the goods Filter lets through, those with Search in their names,
  // and steps the sort on. each scrolls back to the top
  void SetFilter(MarketFilter Filter);
  void SetSearch(const std::string& Search);
  void StepSort();
  MarketFilter CurrentFilter() const { return Filtering; }
  MarketSort CurrentSort() const { return Sorting; }

  // the table's columns, before the OVERVIEW buttons'
  static constexpr std::size_t kColumns = 5;

 private:
  // a line's cells, by column: the good's name, its price, the graph's name,
  // its net and its stock, then its OVERVIEW button
  struct Line {
    std::array<std::string, kColumns> Cells;
    std::unique_ptr<GenericButton> Button;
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
  // the chips' captions and the sort heading's, as the market and the sort
  // have them
  void ShowControls();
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
  MarketOverviewWindow Viewing;
  std::string OverlayName;
  std::string StockName;
  int Thread;
  // the chips, in MarketFilter's order, and the caption each last had
  std::array<std::unique_ptr<GenericButton>, 3> Chips;
  std::array<std::string, 3> ChipText;
  std::unique_ptr<GenericButton> SortButton;
  std::string SortText;
  std::unique_ptr<UITextEntry> SearchBox;
  // the stock box, its rules and its heading line, shown and hidden with the
  // window
  std::vector<std::string> Parts;
  // a line per good ever shown at once, the first Used of them in use
  std::vector<Line> Lines;
  std::size_t Used = 0;
  MarketReport Market;
  PriceHistory Prices;
  // the goods listed, by index in Market, as filtered, searched and sorted
  std::vector<std::size_t> Listed;
  MarketFilter Filtering = MarketFilter::All;
  MarketSort Sorting = MarketSort::Catalogue;
  std::string Searching;
  // the good an open overview is of
  std::size_t Viewed = 0;
  // how far down the goods are scrolled, in lines
  float Offset = 0.f;
  bool Shown = false;
};
