// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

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
struct NetOptions {
  enum class Role { Offline, Host, Join };
  Role Mode = Role::Offline;
  int Machines = 1;
  std::string Address;
  uint16_t Port = kDefaultPort;
  std::string WatchPath = kDefaultWatchPath;
  int WatchEvery = kDefaultWatchEvery;
};

// the options in Args (argv without the program's name). nothing, reported,
// for an option it doesn't know, one missing its value or with a bad one, or
// both --host and --join
std::optional<NetOptions> ParseNetOptions(const std::vector<std::string>& Args);
