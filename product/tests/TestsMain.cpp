// Copyright (c) 2025 Henry Frodsham
#define DOCTEST_CONFIG_IMPLEMENT
#include <doctest/doctest.h>

#include "TestScene.h"
#include "engine/render/RenderSystem.h"

// doctest's own main, but for the renderer: the tests that draw share its
// singleton, which is shut down here once they have all run, as the game's
// main does, rather than among the exit handlers (RenderSystem::Shutdown).
// its window stays hidden, so a test run doesn't take focus from whatever
// the user has open
int main(int argc, char** argv) {
  TestScenePointer() = InstallWorldScene(&RenderSystem::GetInstance());
  RenderSystem::GetInstance().UseHiddenWindow();
  doctest::Context Context(argc, argv);
  const int Result = Context.run();
  RenderSystem::GetInstance().Shutdown();
  return Result;
}
