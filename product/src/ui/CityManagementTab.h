// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <optional>
#include <string>

#include "ui/UIBackdrop.h"
#include "ui/UILabel.h"

// the management tab of the city a player has selected: a panel down the
// left of their viewport headed "Manage <name>". only the heading for now
class CityManagementTab {
 public:
  explicit CityManagementTab(int ThreadId);

  // the tab for the city called City, or hidden for none. as the selection
  // result names it (SelectionResult::City)
  void ShowFor(const std::optional<std::string>& City);

  bool IsOpen() const { return Open; }
  const std::string& Heading() const { return ShownHeading; }

 private:
  UIBackdrop Panel;
  UILabel Title;
  bool Open = false;
  std::string ShownHeading;
};
