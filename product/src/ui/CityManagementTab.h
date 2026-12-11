// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/EventBus.h"
#include "core/EventQueue.h"
#include "input/InputDevice.h"
#include "sim/CityPopulation.h"
#include "sim/InstanceInboxEvent.h"
#include "ui/CityJobsWindow.h"
#include "ui/CityMarketWindow.h"
#include "ui/CityProjectsWindow.h"
#include "ui/GenericButton.h"
#include "ui/UIBackdrop.h"

// the management tab of the city a player has selected: a panel of fixed
// size down the left of their viewport, with a header box across its top
// holding the city's name, centred. a name too long for the header ends in
// "...". below it a box of the city's people: their total out of the most
// its housing holds, then each class's heads. below that a box of actions:
// PROJECTS at its left opens the city's projects window
// (CityProjectsWindow), MARKET at its right its market window
// (CityMarketWindow), and JOBS below PROJECTS its jobs window
// (CityJobsWindow). one window is open at a time, and it closes with the tab
class CityManagementTab {
 public:
  explicit CityManagementTab(int ThreadId);

  // builds the PROJECTS, MARKET and JOBS buttons and the windows they open,
  // which press into Inbox and are answered on InstanceBus. the tab has no
  // button until then. a project's button calls Start with the project's name
  // and a job's - and + call AdjustCap with the job's name and -1 or 1
  void Listen(EventBus& InstanceBus, EventQueue* Inbox, InputDevice* Device,
              std::function<void(const std::string&)> Start = {},
              std::function<void(const std::string&, int32_t)> AdjustCap = {});

  // the tab for the city called City, or hidden for none. as the selection
  // result names it (SelectionResult::City)
  void ShowFor(const std::optional<std::string>& City);
  // the tab's city's people, as CityPopulationEvent sends them, out of
  // Capacity unless it has no limit
  void ShowPopulation(const ClassCounts& Heads,
                      int32_t Capacity = kNoCapacity);
  // what it can build, for its projects window
  void ShowProjects(const CityProjectsEvent& Projects);
  // its security, and its jobs for its jobs window
  void ShowJobs(const CityJobsEvent& Jobs);
  // and its market (CityResourcesEvent), for its market window
  void ShowResources(const MarketReport& Report);

  bool IsOpen() const { return Open; }
  bool ProjectsOpen() const { return Projects && Projects->IsOpen(); }
  bool MarketOpen() const { return Market && Market->IsOpen(); }
  bool JobsOpen() const { return Jobs && Jobs->IsOpen(); }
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
  std::unique_ptr<GenericButton> ProjectsButton;
  std::unique_ptr<CityProjectsWindow> Projects;
  std::unique_ptr<GenericButton> MarketButton;
  std::unique_ptr<CityMarketWindow> Market;
  std::unique_ptr<GenericButton> JobsButton;
  std::unique_ptr<CityJobsWindow> Jobs;
  std::string TotalName;
  std::string SecurityName;
  std::array<std::string, kSocialClassCount> CountNames;
  // everything on the panel, shown and hidden with it
  std::vector<std::string> Parts;
  int Thread;
  bool Open = false;
  std::string ShownTitle;
};
