// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "engine/core/EventQueue.h"
#include "engine/input/InputDevice.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/GenericLoadingProgress.h"
#include "engine/ui/UIBackdrop.h"
#include "sim/CityHousing.h"
#include "sim/CityResources.h"

// the city management tab's PROJECTS button and the projects window's X,
// pressed on the main thread, as they reach the instance's inbox
struct OpenCityProjectsCommand {};
struct CloseCityProjectsCommand {};
// the button on a line of the projects window, counted from 0. the line's
// project is looked up on the instance's thread (ProjectOn), which owns it
// and whether shift was held, which queues the project instead of starting it
struct CityProjectPressedCommand {
  std::size_t Line;
  bool Queue = false;
};

// a city's projects: a window titled Projects in the middle of the
// viewport, closed by the X in its top right corner, with a line for each
// project the city can build, in a box inside it: a button that starts it
// (or queues it, with shift), replaced by a bar of how far it is while it is
// under way, and back once it is done. a queued project shows an empty bar
// with its place in the queue, #1 being next, to the bar's right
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
  // and takes, if anything. Queued indexes Projects, next first. kept up to
  // date whether the window is open or not
  void ShowProjects(const std::vector<CityProjectSpec>& Projects,
                    int32_t Active, int32_t Percent,
                    const std::vector<ResourceSpec>& Goods = {},
                    const std::vector<int32_t>& Queued = {});

 private:
  // a project's line: its button, and its bar in the same place
  struct Row {
    std::unique_ptr<GenericButton> Button;
    std::unique_ptr<GenericLoadingProgress> Bar;
    // the text right of the bar that says its place in the queue
    std::string Number;
    std::string Project;
    std::string Caption;
    // its project under way: its bar shows in place of its button
    bool Building = false;
    // its place in the queue, from 1, or 0 when it is not waiting
    int Place = 0;
  };

  void Show(bool Visible);
  void ShowRow(const Row& Line, bool Visible) const;
  Row& RowFor(std::size_t Index);

  InputDevice* Device;
  EventQueue* Inbox;
  int Thread;
  UIBackdrop Window;
  std::string OverlayName;
  std::string BoxName;
  GenericButton CloseButton;
  std::vector<Row> Rows;
  // the lines in use: the city's projects
  std::size_t Used = 0;
  bool Shown = false;
};
