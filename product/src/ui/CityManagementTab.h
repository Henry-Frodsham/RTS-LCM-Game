// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <optional>
#include <string>

#include "ui/UIBackdrop.h"

// the management tab of the city a player has selected: a panel of fixed
// size down the left of their viewport, with a header box across its top
// holding the city's name, centred. a name too long for the header ends in
// "...". nothing else yet
class CityManagementTab {
 public:
  explicit CityManagementTab(int ThreadId);

  // the tab for the city called City, or hidden for none. as the selection
  // result names it (SelectionResult::City)
  void ShowFor(const std::optional<std::string>& City);

  bool IsOpen() const { return Open; }
  // the name in its header
  const std::string& Title() const { return ShownTitle; }

 private:
  void Show(bool Visible);

  UIBackdrop Panel;
  std::string OverlayName;
  std::string HeaderName;
  std::string TitleName;
  bool Open = false;
  std::string ShownTitle;
};
