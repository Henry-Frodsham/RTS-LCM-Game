// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>
#include <vector>

#include "core/EventQueue.h"
#include "input/InputDevice.h"
#include "sim/CityResources.h"
#include "ui/GenericButton.h"
#include "ui/ScrollBar.h"
#include "ui/UIBackdrop.h"

// the city management tab's MARKET button and the market window's X,
// pressed on the main thread, as they reach the instance's inbox
struct OpenCityMarketCommand {};
struct CloseCityMarketCommand {};

// a city's market: a window titled Market in the middle of the viewport,
// closed by the X in its top right corner, holding a ruled table with a
// heading line, then a line for each good its report names with its supply
// and demand a minute, its price, the net of the two (green above none, red
// below) and the city's stock of it. no buying or selling yet. goods
// past the box's bottom are reached by scrolling (docs/CityEconomy.md)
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
  // the first good shown
  std::size_t FirstShown() const { return static_cast<std::size_t>(Offset); }

 private:
  // a line's cells, the label first and then each figure, by column
  using Line = std::vector<std::string>;

  void Show(bool Visible);
  void ShowLine(const Line& Row, bool Visible) const;
  // the Index'th line down, added if there is none yet
  const Line& LineFor(std::size_t Index);
  // shows the goods from the first shown, a line each, as many as fit
  void Refresh();
  // how many goods' lines fit in the box, and how far down the goods
  // scroll before the last of them is shown
  static std::size_t Fit();
  float MaxOffset() const;
  // and its colour, as OverlayEditTextEvent takes it
  void SetText(const std::string& Name, const std::string& Text,
               const std::string& Colour = "USE_OLD") const;

  UIBackdrop Window;
  GenericButton CloseButton;
  // down the box's left, beside the goods
  ScrollBar Bar;
  std::string OverlayName;
  std::string StockName;
  int Thread;
  // the stock box, its rules and its heading line, shown and hidden with the
  // window
  std::vector<std::string> Parts;
  // a line per good ever shown at once, the first Used of them in use
  std::vector<Line> Lines;
  std::size_t Used = 0;
  MarketReport Market;
  // how far down the goods are scrolled, in lines
  float Offset = 0.f;
  bool Shown = false;
};
