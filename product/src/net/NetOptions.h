// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

// this game's matches on a network, among any other game's (LanAdvert)
inline constexpr const char* kLanGame = "RTS LCM GAME";
inline constexpr uint16_t kDefaultPort = 7777;
inline constexpr int kDefaultWatchEvery = 20;
inline constexpr const char* kDefaultWatchPath = "state.json";

// how this machine plays, from the command line:
//   (nothing)              offline
//   --host N [--port P]    hosts a match of N machines, this one included
//   --join HOST [--port P] joins the match HOST is hosting
// and with any of them:
//   --watch FILE           where the game state is written while a watcher
//                          is open (StateDump.h, tools/watch_state.py),
//                          state.json in the working folder by default
//   --watch-every TICKS    how often, 20 ticks (a second) by default
//   --fuzz SEED            plays at random, as the same SEED always plays
//                          (FuzzInput.h, tools/sweep.py), for as long as
//   --fuzz-seconds N       N seconds, then closes. 0, the default, is
//                          until the window is closed
//   --drive DIR            plays from commands written to DIR/commands.jsonl,
//                          in a window that is never shown, and answers in
//                          DIR/results.jsonl (DriveRunner.h, tools/drive.py)
//   --max-fps N            draws no more than N frames a second, sleeping
//                          between them. unlimited by default
struct NetOptions {
  enum class Role { Offline, Host, Join };
  Role Mode = Role::Offline;
  int Machines = 1;
  std::string Address;
  uint16_t Port = kDefaultPort;
  std::string WatchPath = kDefaultWatchPath;
  int WatchEvery = kDefaultWatchEvery;
  std::optional<int> FuzzSeed;
  int FuzzSeconds = 0;
  std::string DrivePath;
  int MaxFps = 0;
};

// the options in Args (argv without the program's name). nothing, reported,
// for an option it doesn't know, one missing its value or with a bad one, or
// both --host and --join
std::optional<NetOptions> ParseNetOptions(const std::vector<std::string>& Args);
