// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/EventQueue.h"
#include "input/InputDevice.h"
#include "sim/InstanceInboxEvent.h"
#include "ui/GenericButton.h"
#include "ui/UIBackdrop.h"

// the city management tab's JOBS button and the jobs window's X, pressed on
// the main thread, as they reach the instance's inbox
struct OpenCityJobsCommand {};
struct CloseCityJobsCommand {};
// the mode button beside the jobs window's Line'th job
struct JobModePressedCommand {
  std::size_t Line;
};

// a city's jobs: a window in the middle of the viewport, closed by the X in
// its top right corner, holding a bordered box of the city's jobs filled out
// of its slots, a line for each kind of job in priority order, its filled
// out of its slots beside a button saying how it is worked (JobMode), then
// an UNEMPLOYED section of each class's heads with no job
class CityJobsWindow {
 public:
  CityJobsWindow(InputDevice* Device, EventQueue* Inbox, int ThreadId);

  void Open() { Show(true); }
  void Close() { Show(false); }
  bool IsOpen() const { return Shown; }

  // the city's jobs, as CityJobsEvent sends them. kept up to date whether
  // the window is open or not
  void ShowJobs(const CityJobsEvent& Jobs);

  // the name of the job on the window's Line'th job line, and how it is
  // worked, as last shown, or none past its last
  std::optional<std::string> JobOn(std::size_t Line) const;
  std::optional<JobMode> ModeOn(std::size_t Line) const;

 private:
  // a line of the box: a label, and its value in a column
  struct Line {
    std::string Label;
    std::string Value;
  };
  void Show(bool Visible);
  void ShowLine(const Line& Row, bool Visible) const;
  void ShowButton(std::size_t Job, bool Visible) const;
  Line& LineFor(std::size_t Index);
  void AddButtonFor(std::size_t Job);
  void SetText(const std::string& Name, const std::string& Text) const;

  UIBackdrop Window;
  GenericButton CloseButton;
  InputDevice* Device;
  EventQueue* Inbox;
  int Thread;
  std::string OverlayName;
  std::string BoxName;
  std::vector<Line> Lines;
  // each job line's mode button
  std::vector<std::unique_ptr<GenericButton>> Buttons;
  // each job line's job, and how it is worked, as last shown
  std::vector<std::string> JobNames;
  std::vector<JobMode> JobModes;
  // the lines in use: the total, the city's kinds of job, the unemployed
  // heading and a line per class
  std::size_t Used = 0;
  bool Shown = false;
};
