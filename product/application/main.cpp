// Copyright (c) 2025 Henry Frodsham
#include <doctest/doctest.h>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "Application.h"
#include "net/NetOptions.h"

// stop SDL hijacking main
#undef main

// startup function, delegates responsibility to the application class
int main(int argc, char** argv) {
  // the command line can skip the menu's host and join buttons
  const std::optional<NetOptions> Options =
      ParseNetOptions(std::vector<std::string>(argv + 1, argv + argc));
  if (!Options) {
    return 1;
  }

  auto MainApp = std::make_unique<Application>(*Options);

  MainApp->Start();

  // shutdown. the renderer goes last, once nothing is left to draw with it,
  // and before main returns rather than among the exit handlers
  MainApp.reset();
  RenderSystem::GetInstance().Shutdown();
  return 0;
}
