// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <string>
#include <vector>

#include "core/EventQueue.h"
#include "input/InputDevice.h"
#include "sim/CityResources.h"
#include "ui/GenericButton.h"
#include "ui/UIBackdrop.h"

// the city management tab's MARKET button and the market window's X,
// pressed on the main thread, as they reach the instance's inbox
struct OpenCityMarketCommand {};
struct CloseCityMarketCommand {};

// a city's market: a window in the middle of the viewport, closed by the X
// in its top right corner, holding a bordered box with a line for each
// resource (kResources) and the city's stock of it. no buying or selling
// yet (docs/CityEconomy.md)
class CityMarketWindow {
 public:
  CityMarketWindow(InputDevice* Device, EventQueue* Inbox, int ThreadId);

  void Open() { Show(true); }
  void Close() { Show(false); }
  bool IsOpen() const { return Shown; }

  // the city's stock, as CityResourcesEvent sends it. kept up to date
  // whether the window is open or not
  void ShowStock(const ResourceCounts& Stock);

 private:
  void Show(bool Visible);
  void SetText(const std::string& Name, const std::string& Text);

  UIBackdrop Window;
  GenericButton CloseButton;
  std::string OverlayName;
  std::string StockName;
  std::array<std::string, kResourceCount> AmountNames;
  // the stock box and every line in it, shown and hidden with the window
  std::vector<std::string> Parts;
  bool Shown = false;
};
