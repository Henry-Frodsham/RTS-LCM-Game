// Copyright (c) 2025 Henry Frodsham
#include <doctest/doctest.h>

#include "Application.h"

// stop SDL hijacking main
#undef main

// startup function, delegates responsibility to the application class
int main(int argc, char** argv) {
  Application* MainApp = new Application();

  MainApp->Start();

  // shutdown. the renderer goes last, once nothing is left to draw with it,
  // and before main returns rather than among the exit handlers
  delete MainApp;
  RenderSystem::GetInstance().Shutdown();
  return 0;
}
