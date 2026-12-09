// Copyright (c) 2025 Henry Frodsham
#include <doctest/doctest.h>

#include <chrono>  // NOLINT(build/c++11)
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Application.h"
#include "ConfigManager.h"
#include "NetOptions.h"
#include "NetSession.h"
#include "PlayerNumbering.h"

// stop SDL hijacking main
#undef main

namespace {
// how long a host waits for the rest of its match, and a machine joining one
// for the host to start it
constexpr std::chrono::minutes kLobbyWait{5};

// sets up the match the command line asks for. null offline, and null with
// Failed set if it asked for one that couldn't be made
std::unique_ptr<NetSession> SetUpMatch(const NetOptions& Options,
                                       bool* Failed) {
  std::unique_ptr<NetSession> Session;
  if (Options.Mode == NetOptions::Role::Host) {
    Session = NetSession::Listen(Options.Port);
    // the host's globe settings are the match's
    ErrorReporter Reporter;
    ConfigManager Globe("GlobeSettings", &Reporter);
    MatchSettings Terms;
    Terms.Peers = Options.Machines;
    Terms.Seed = Globe.GetValueOrDefault<unsigned int>("CreationSeed");
    Terms.Subdivisions =
        Globe.GetValueOrDefault<unsigned int>("NumSubdivisions");
    Terms.Radius = Globe.GetValueOrDefault<float>("PlanetRadius");
    if (Session && !Session->WaitForPlayers(Terms, kLobbyWait)) {
      Session.reset();
    }
  } else if (Options.Mode == NetOptions::Role::Join) {
    Session = NetSession::Join(Options.Address, Options.Port, kLobbyWait);
  }
  *Failed = Options.Mode != NetOptions::Role::Offline && !Session;
  return Session;
}
}  // namespace

// startup function, delegates responsibility to the application class
int main(int argc, char** argv) {
  const std::optional<NetOptions> Options =
      ParseNetOptions(std::vector<std::string>(argv + 1, argv + argc));
  if (!Options) {
    return 1;
  }
  // before the window opens, so a match is settled before anyone plays
  bool Failed = false;
  std::unique_ptr<NetSession> Session = SetUpMatch(*Options, &Failed);
  if (Failed) {
    return 1;
  }
  if (Session) {
    SetLocalPeer(Session->Settings().LocalPeer);
  }

  Application* MainApp = new Application(Session.get());

  MainApp->Start();

  // shutdown. the renderer goes last, once nothing is left to draw with it,
  // and before main returns rather than among the exit handlers. the match
  // goes after the application that steps in it
  delete MainApp;
  Session.reset();
  RenderSystem::GetInstance().Shutdown();
  return 0;
}
