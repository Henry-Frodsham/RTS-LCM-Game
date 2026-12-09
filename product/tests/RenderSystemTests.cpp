// Copyright (c) 2025 Henry Frodsham
#include <doctest/doctest.h>

#include "RenderSystem.h"

TEST_CASE("RenderSystem - singleton behaviour") {
  CHECK_NOTHROW(RenderSystem::GetInstance());
}

TEST_CASE("RenderSystem - new viewport") {
  RenderSystem* Obj = &RenderSystem::GetInstance();
  Obj->Init();
  CHECK(Obj->CreateViewPort() != nullptr);
}

// SDL2 needed SDL_HINT_WINDOWS_DPI_AWARENESS set to "permonitorv2" for this.
// SDL3 removed the hint and does it itself when the video subsystem starts,
// before Ogre makes its window
TEST_CASE("RenderSystem - the process is per monitor (v2) DPI aware once it "
         "is up") {
  RenderSystem::GetInstance().Init();
  CHECK(AreDpiAwarenessContextsEqual(
      GetThreadDpiAwarenessContext(),
      DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2));
}
