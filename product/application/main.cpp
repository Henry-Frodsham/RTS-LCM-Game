// Copyright (c) 2025 Henry Frodsham
#include <doctest/doctest.h>

#ifdef _MSC_VER
#include <crtdbg.h>
#include <cstdlib>
#endif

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

#ifdef _MSC_VER
  if (Options->FuzzSeed) {
    // a failed assert reaches the debugger sweeping under it, not a dialog
    // nobody is there to answer
    for (const int Kind : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
      _CrtSetReportMode(Kind, _CRTDBG_MODE_DEBUG | _CRTDBG_MODE_FILE);
      _CrtSetReportFile(Kind, _CRTDBG_FILE_STDERR);
    }
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
  }
#endif

  if (!Options->DrivePath.empty()) {
    // played from outside, so there is nobody to look at it, and a window
    // taking focus would be in the way of whoever is at the machine
    RenderSystem::GetInstance().UseHiddenWindow();
  }
  auto MainApp = std::make_unique<Application>(*Options);

  MainApp->Start();

  // shutdown. the renderer goes last, once nothing is left to draw with it,
  // and before main returns rather than among the exit handlers
  MainApp.reset();
  RenderSystem::GetInstance().Shutdown();
  return 0;
}
