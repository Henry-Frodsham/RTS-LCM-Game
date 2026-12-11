// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <optional>
#include <string>
#include <vector>

#include "sim/CityPopulation.h"
#include "ui/UIBackdrop.h"

// the management tab of the city a player has selected: a panel of fixed
// size down the left of their viewport, with a header box across its top
// holding the city's name, centred. a name too long for the header ends in
// "...". below it a box of the city's people: their total, then each class's
// heads and share of it
class CityManagementTab {
 public:
  explicit CityManagementTab(int ThreadId);

  // the tab for the city called City, or hidden for none. as the selection
  // result names it (SelectionResult::City)
  void ShowFor(const std::optional<std::string>& City);
  // the tab's city's people, as CityPopulationEvent sends them
  void ShowPopulation(const ClassCounts& Heads);

  bool IsOpen() const { return Open; }
  // the name in its header
  const std::string& Title() const { return ShownTitle; }

 private:
  void Show(bool Visible);
  // a line of the population box: Label on the left, and a value in a
  // column, named for Key. returns the value's name
  std::string AddPopulationRow(int Row, const std::string& Label,
                               const std::string& Key);
  void SetText(const std::string& Name, const std::string& Text);

  UIBackdrop Panel;
  std::string OverlayName;
  std::string HeaderName;
  std::string TitleName;
  std::string PopulationName;
  std::string TotalName;
  std::array<std::string, kSocialClassCount> CountNames;
  // everything on the panel, shown and hidden with it
  std::vector<std::string> Parts;
  int Thread;
  bool Open = false;
  std::string ShownTitle;
};
