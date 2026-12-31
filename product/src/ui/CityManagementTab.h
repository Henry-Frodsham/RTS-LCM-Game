// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/input/InputDevice.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/UIBackdrop.h"
#include "sim/CityPopulation.h"
#include "sim/InstanceInboxEvent.h"
#include "ui/CityBuildingsWindow.h"
#include "ui/CityConstructionWindow.h"
#include "ui/CityMarketWindow.h"
#include "ui/CityPopulationWindow.h"
#include "ui/CityProjectsWindow.h"

// the management tab of the city a player has selected: a panel of fixed
// size down the left of their viewport, with a header box across its top
// holding the city's name, centred. a name too long for the header ends in
// "...". below it a box of the city's people: their total out of the most
// its housing holds, then its security, then for a village its parent city,
// or for a city that founds villages how many it has of the most it may.
// below that a box of actions: PROJECTS at its left opens the city's
// projects window (CityProjectsWindow), MARKET at its right its market window
// (CityMarketWindow), BUILDINGS below PROJECTS its buildings window
// (CityBuildingsWindow), and POPULATION below MARKET its population window
// (CityPopulationWindow), and CONSTRUCTION in a row of its own opens its
// construction window (CityConstructionWindow), the one place that is
// reached from. one window is open at a time, and it closes with
// the tab.
// at the bottom, a box of the city's worst problems, a line each
// (FindProblems), or "No problems"
class CityManagementTab {
 public:
  explicit CityManagementTab(int ThreadId);

  // builds the PROJECTS, MARKET, BUILDINGS and POPULATION buttons and the
  // windows they open, which press into Inbox and are answered on InstanceBus.
  // the tab has no button until then. a project's button calls Start with the
  // project's name, and whether it was pressed to queue it, and a building's
  // fund, open and buy buttons Fund, Open and Buy with the building's
  void Listen(EventBus& InstanceBus, EventQueue* Inbox, InputDevice* Device,
              std::function<void(const std::string&, bool)> Start = {},
              std::function<void(const std::string&)> Fund = {},
              std::function<void(const std::string&)> Buy = {},
              std::function<void(const std::string&)> Open = {});

  // the tab for the city called City, or hidden for none. as the selection
  // result names it (SelectionResult::City)
  void ShowFor(const std::optional<std::string>& City);
  // the tab's city's people, as CityPopulationEvent sends them, out of
  // Capacity unless it has no limit
  void ShowPopulation(const ClassCounts& Heads,
                      int32_t Capacity = kNoCapacity);
  // each class's heads, needs met, living, income and savings, for its
  // population window
  void ShowClasses(const CityPopulationEvent& Classes);
  // what it can build, for its projects window
  void ShowProjects(const CityProjectsEvent& Projects);
  // its security and problems, and its buildings for its buildings window
  void ShowBuildings(const CityBuildingsEvent& Buildings);
  // and its market (CityResourcesEvent), for its market window
  void ShowResources(const MarketReport& Report);
  // scrolls the open window that scrolls, its lines up for Notches above
  // none. false, scrolling nothing, with none open
  bool Scroll(float Notches);

  bool IsOpen() const { return Open; }
  bool ProjectsOpen() const { return Projects && Projects->IsOpen(); }
  bool MarketOpen() const { return Market && Market->IsOpen(); }
  bool BuildingsOpen() const { return Buildings && Buildings->IsOpen(); }
  bool ManageOpen() const { return Buildings && Buildings->ManageOpen(); }
  bool ConstructionOpen() const {
    return Construction && Construction->IsOpen();
  }
  bool PopulationOpen() const { return People && People->IsOpen(); }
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
  // a row of buttons' height, and the middle of the actions box's Row
  static float ButtonRowHeight();
  static float ActionRowMiddle(int Row);
  void CloseWindows();

  UIBackdrop Panel;
  std::string OverlayName;
  std::string HeaderName;
  std::string TitleName;
  std::string PopulationName;
  std::string ActionsName;
  std::string ProblemsName;
  std::array<std::string, kMaxProblems> ProblemLines;
  std::unique_ptr<GenericButton> ProjectsButton;
  std::unique_ptr<CityProjectsWindow> Projects;
  std::unique_ptr<GenericButton> MarketButton;
  std::unique_ptr<CityMarketWindow> Market;
  std::unique_ptr<GenericButton> BuildingsButton;
  std::unique_ptr<CityBuildingsWindow> Buildings;
  std::unique_ptr<GenericButton> ConstructionButton;
  std::unique_ptr<CityConstructionWindow> Construction;
  std::unique_ptr<GenericButton> PopulationButton;
  std::unique_ptr<CityPopulationWindow> People;
  std::string TotalName;
  std::string SecurityName;
  std::string BoundLabelName;
  std::string BoundName;
  // everything on the panel, shown and hidden with it
  std::vector<std::string> Parts;
  int Thread;
  bool Open = false;
  std::string ShownTitle;
};
