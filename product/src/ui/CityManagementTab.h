// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/EventBus.h"
#include "core/EventQueue.h"
#include "input/InputDevice.h"
#include "sim/CityPopulation.h"
#include "ui/CityProjectsWindow.h"
#include "ui/GenericButton.h"
#include "ui/UIBackdrop.h"

// the management tab of the city a player has selected: a panel of fixed
// size down the left of their viewport, with a header box across its top
// holding the city's name, centred. a name too long for the header ends in
// "...". below it a box of the city's people: their total, then each class's
// heads. below that a box of actions: PROJECTS opens the city's projects
// window (CityProjectsWindow), which closes with the tab
class CityManagementTab {
 public:
  explicit CityManagementTab(int ThreadId);

  // builds the PROJECTS button and the window it opens, which press into
  // Inbox and are answered on InstanceBus. the tab has no button until then
  void Listen(EventBus& InstanceBus, EventQueue* Inbox, InputDevice* Device);

  // the tab for the city called City, or hidden for none. as the selection
  // result names it (SelectionResult::City)
  void ShowFor(const std::optional<std::string>& City);
  // the tab's city's people, as CityPopulationEvent sends them
  void ShowPopulation(const ClassCounts& Heads);

  bool IsOpen() const { return Open; }
  bool ProjectsOpen() const { return Projects && Projects->IsOpen(); }
  // the name in its header
  const std::string& Title() const { return ShownTitle; }

 private:
  void Show(bool Visible);
  // a line of the population box: Label on the left, and a value in a
  // column, named for Key. returns the value's name
  std::string AddPopulationRow(int Row, const std::string& Label,
                               const std::string& Key);
  void SetText(const std::string& Name, const std::string& Text);
  // the actions box's top, under the population box, and its height
  static float ActionsTop();
  static float ActionsHeight();

  UIBackdrop Panel;
  std::string OverlayName;
  std::string HeaderName;
  std::string TitleName;
  std::string PopulationName;
  std::string ActionsName;
  std::unique_ptr<GenericButton> ProjectsButton;
  std::unique_ptr<CityProjectsWindow> Projects;
  std::string TotalName;
  std::array<std::string, kSocialClassCount> CountNames;
  // everything on the panel, shown and hidden with it
  std::vector<std::string> Parts;
  int Thread;
  bool Open = false;
  std::string ShownTitle;
};
