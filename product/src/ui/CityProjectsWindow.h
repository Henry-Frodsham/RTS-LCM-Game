// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/EventQueue.h"
#include "input/InputDevice.h"
#include "sim/CityHousing.h"
#include "sim/CityResources.h"
#include "ui/GenericButton.h"
#include "ui/GenericLoadingProgress.h"
#include "ui/UIBackdrop.h"

// the city management tab's PROJECTS button and the projects window's X,
// pressed on the main thread, as they reach the instance's inbox
struct OpenCityProjectsCommand {};
struct CloseCityProjectsCommand {};
// the button on a line of the projects window, counted from 0. the line's
// project is looked up on the instance's thread (ProjectOn), which owns it
struct CityProjectPressedCommand {
  std::size_t Line;
};

// a city's projects: a window titled Projects in the middle of the
// viewport, closed by the X in its top right corner, with a line for each
// project the city can build: a button that starts it, replaced by a bar of
// how far it is while it is under way, and back once it is done
class CityProjectsWindow {
 public:
  CityProjectsWindow(InputDevice* Device, EventQueue* Inbox, int ThreadId);

  void Open() { Show(true); }
  void Close() { Show(false); }
  bool IsOpen() const { return Shown; }
  // the name of the project on Line, if it has one
  std::optional<std::string> ProjectOn(std::size_t Line) const;

  // what the city can build, and how far it is, as CityProjectsEvent sends
  // them: Active indexes Projects, or is -1 for none, Percent is 0 to 100,
  // and Goods names their materials. a button says what its project costs
  // and takes, if anything. kept up to date whether the window is open or
  // not
  void ShowProjects(const std::vector<CityProjectSpec>& Projects,
                    int32_t Active, int32_t Percent,
                    const std::vector<ResourceSpec>& Goods = {});

 private:
  // a project's line: its button, and its bar in the same place
  struct Row {
    std::unique_ptr<GenericButton> Button;
    std::unique_ptr<GenericLoadingProgress> Bar;
    std::string Project;
    std::string Caption;
    // its project under way: its bar shows in place of its button
    bool Building = false;
  };

  void Show(bool Visible);
  void ShowRow(const Row& Line, bool Visible) const;
  Row& RowFor(std::size_t Index);

  InputDevice* Device;
  EventQueue* Inbox;
  int Thread;
  UIBackdrop Window;
  GenericButton CloseButton;
  std::vector<Row> Rows;
  // the lines in use: the city's projects
  std::size_t Used = 0;
  bool Shown = false;
};
