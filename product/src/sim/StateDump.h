// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <chrono>
#include <cstdint>
#include <filesystem>  // NOLINT(build/c++17)
#include <functional>
#include <string>

#include <entt/entt.hpp>
#include <nlohmann/json.hpp>

// the simulation's state as JSON, for a watcher outside the game to read
// (tools/watch_state.py): the tick, the state's hash (StateHash.h), every
// player's money, and each city, unit and caravan, in entity order. a pure
// function of the registry, so the same state always dumps alike
nlohmann::json DumpSimulation(const entt::registry& Registry, uint64_t Tick);

// writes DumpSimulation to Path every EveryTicks ticks, but only while a
// watcher is open: one touches Path + ".watching" every moment it watches
// (tools/watch_state.py), and a heartbeat older than kWatcherGone means it
// has gone. the file is replaced whole (written beside it, then renamed over
// it) so a watcher never reads half of one. a write that fails is reported
// once and tried again at the next one due. world thread only
class StateWatch {
 public:
  using Clock = std::filesystem::file_time_type::clock;
  static constexpr std::chrono::seconds kWatcherGone{5};
  static constexpr uint64_t kUiEveryFrames = 15;
  // a UI write that fails is tried again next frame, and reported only once
  // this many in a row have: a watcher reading the file holds it for a moment
  // (Windows won't replace a file that is open), which isn't news
  static constexpr int kUiGiveUp = 100;

  // Now is the time a heartbeat is judged against
  StateWatch(std::string Path, int EveryTicks,
             std::function<Clock::time_point()> Now = Clock::now);

  // counts a tick the world has run, and writes the state if one is due and
  // a watcher is open
  void OnTick(const entt::registry& Registry);

  // counts a frame drawn, and writes what Dump gives to the UI's file (Path
  // with .ui.json for its extension) every kUiEveryFrames while a watcher is
  // open. Dump is only called when one is due. main thread only
  void OnFrame(const std::function<nlohmann::json()>& Dump);

  // whether a watcher's heartbeat is fresh
  bool Watched() const;

  uint64_t Ticks() const { return Tick; }

 private:
  // replaces the file at To whole. false if it could not
  static bool Write(const std::string& To, const nlohmann::json& State);

  std::string Path;
  std::string UiPath;
  std::string Heartbeat;
  int Every;
  std::function<Clock::time_point()> Now;
  uint64_t Tick = 0;
  bool Reported = false;
  uint64_t Frame = 0;
  bool UiReported = false;
  int UiFailures = 0;
};
