// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <atomic>
#include <chrono>  // NOLINT(build/c++11)
#include <cstdint>
#include <memory>
#include <string>
#include <thread>  // NOLINT(build/c++11)
#include <vector>

#include "engine/core/ErrorReporter.h"
#include "engine/core/EventQueue.h"
#include "engine/net/LanDiscovery.h"

// every host the browser can see, whenever that changes
struct LanGamesEvent {
  std::vector<LanGame> Games;
};

// lists the matches of one game hosted on this network (LanDiscovery.h). on a
// thread of its own it probes Targets on the discovery port every second, and
// posts a LanGamesEvent to the queue it was given whenever a host appears,
// changes, or hasn't answered for a few seconds (AGENTS.md rule 1)
class LanBrowser {
 public:
  // the limited broadcast address reaches every host on the local network,
  // and loopback this machine's whatever the network does with broadcasts
  static std::vector<std::string> DefaultTargets() {
    return {"255.255.255.255", "127.0.0.1"};
  }

  // Game is as in LanAdvert, and Targets are IPv4 addresses in dots. null,
  // reported, if the network can't be started
  static std::unique_ptr<LanBrowser> Start(
      EventQueue* Out, const std::string& Game, uint16_t DiscoveryPort,
      std::vector<std::string> Targets = DefaultTargets());

  ~LanBrowser();
  LanBrowser(const LanBrowser&) = delete;
  LanBrowser& operator=(const LanBrowser&) = delete;

 private:
  LanBrowser(EventQueue* Out, const std::string& Game, uint16_t DiscoveryPort,
             std::vector<std::string> Targets);
  void Run();
  void Probe();

  ErrorReporter Reporter;
  EventQueue* Games;
  std::string Game;
  uint16_t Port;
  std::vector<std::string> Targets;
  bool EnetStarted = false;
  std::unique_ptr<LanSocket> Socket;
  LanGameList Heard;
  std::atomic<bool> Stopping{false};
  std::thread Thread;
};
