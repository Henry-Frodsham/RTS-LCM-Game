// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <SDL3/SDL.h>

#include <chrono>      // NOLINT(build/c++11)
#include <deque>       // NOLINT(build/include_order)
#include <functional>  // NOLINT(build/include_order)
#include <memory>
#include <mutex>  // NOLINT(build/c++11)
#include <nlohmann/json.hpp>
#include <optional>  // NOLINT(build/include_order)
#include <string>    // NOLINT(build/include_order)
#include <vector>    // NOLINT(build/include_order)

#include "engine/input/FuzzInput.h"

class Application;

// lets something outside the game play it and measure it (--drive DIR,
// tools/drive.py). commands are JSON lines appended to DIR/commands.jsonl;
// the answer to each is a line in DIR/results.jsonl, in order. a command that
// takes time (a wait, a drag, a measure) holds the ones behind it, so a
// script is just a list. input goes in as SDL events, never through the
// desktop, so playing doesn't touch what the person at the machine is doing
//
// commands: state, ui, click, key, move, wheel, drag, type, wait, measure,
// new_game, populate, money, speed, world, quit. docs/Driving.md lists what
// each takes. main thread only, except NoteTick
class DriveRunner {
 public:
  DriveRunner(Application* Owner, std::string Dir, SDL_WindowID Window);

  // once a frame, first. WholeFrameMs is how long the last frame took
  void Frame(double WholeFrameMs);
  // a tick's length, from the pool thread that ran it
  void NoteTick(double Ms);

  bool Quitting() const { return Quit; }
  // how much faster than the clock the game runs
  float Speed() const { return SpeedFactor; }

 private:
  // a command being carried out: Cmd's name picks what Run does each frame
  // until it has an answer
  struct Active {
    nlohmann::json Cmd;
    int Age = 0;  // frames since it began
    std::chrono::steady_clock::time_point Began;
    nlohmann::json Memo = nlohmann::json::object();
    // a measure's commands run while it records (its "during"), one at a time
    std::unique_ptr<Active> Child;
  };

  void ReadNewCommands();
  void Answer(const nlohmann::json& Cmd, nlohmann::json Result);
  std::optional<nlohmann::json> Run(Active* Now);
  // lets go of what a command left held when it is cut short
  void Abandon(const Active& Cut);

  // the commands
  nlohmann::json DescribeState();
  nlohmann::json ListUi(const nlohmann::json& Cmd);
  std::optional<nlohmann::json> Click(Active* Now);
  std::optional<nlohmann::json> PressKey(Active* Now);
  std::optional<nlohmann::json> Drag(Active* Now);
  std::optional<nlohmann::json> Wait(Active* Now);
  std::optional<nlohmann::json> Measure(Active* Now);
  std::optional<nlohmann::json> NewGame(Active* Now);
  std::optional<nlohmann::json> ScreenShot(Active* Now);
  nlohmann::json Populate(const nlohmann::json& Cmd);
  nlohmann::json DescribeWorld(const nlohmann::json& Cmd);

  // where an element is on screen, in pixels: false if it isn't showing
  bool PixelsOf(const std::string& Name, float* X, float* Y, float* W,
                float* H) const;
  void Inject(const std::vector<SDL_Event>& Events);
  // the simulation is idle, so its registry may be read
  bool WorldReadable() const;
  void WindowSize(int* Width, int* Height) const;

  Application* App;
  std::string Dir;
  FuzzInput Events;
  std::string CommandsPath;
  std::string ResultsPath;
  uint64_t Consumed = 0;  // bytes of the commands file already read
  std::string Partial;    // the last line, if it was cut short
  std::deque<nlohmann::json> Queue;
  std::optional<Active> Current;
  bool Quit = false;
  float SpeedFactor = 1.f;
  uint64_t FrameCount = 0;

  // what a measure collects, a frame at a time
  struct Recording {
    bool On = false;
    std::vector<double> Frame, Render, Queue, UiUpdate, UiRender;
    std::vector<double> Gpu, GpuScene, GpuUi;
    uint32_t LastGpuFrame = 0;
    std::vector<double> Draws;
    uint64_t StartedAt = 0;
    double StartMemoryMb = 0;
    uint64_t StartTicks = 0;
  } Rec;
  std::mutex TickLock;
  std::vector<double> TickMs;
};
