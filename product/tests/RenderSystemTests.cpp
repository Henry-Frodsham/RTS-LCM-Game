// Copyright (c) 2025 Henry Frodsham
#include <doctest/doctest.h>

#ifdef _WIN32
#include <Windows.h>
#endif

#include <utility>

#include "render/RenderSystem.h"

TEST_CASE("RenderSystem - the frame stats overlay is only asked of bgfx in "
         "a debug build") {
#ifdef NDEBUG
  CHECK_EQ(BgfxDebugFlags(true), BGFX_DEBUG_NONE);
#else
  CHECK_EQ(BgfxDebugFlags(true), BGFX_DEBUG_STATS);
#endif
}

TEST_CASE("RenderSystem - the frame stats overlay is off when not asked for") {
  CHECK_EQ(BgfxDebugFlags(false), BGFX_DEBUG_NONE);
}

TEST_CASE("RenderSystem - asking for frame stats turns on nothing else") {
  const uint32_t Others = BGFX_DEBUG_WIREFRAME | BGFX_DEBUG_IFH |
                          BGFX_DEBUG_TEXT | BGFX_DEBUG_PROFILER;
  CHECK_EQ(BgfxDebugFlags(true) & Others, 0u);
}

TEST_CASE("RenderSystem - singleton behaviour") {
  CHECK_NOTHROW(RenderSystem::GetInstance());
}

TEST_CASE("RenderSystem - the window isn't closed until its close button is "
         "pressed") {
  RenderSystem::GetInstance().Init();
  CHECK_FALSE(RenderSystem::GetInstance().IsWindowClosed());
}

TEST_CASE("RenderSystem - only a close request for the watched window "
         "closes it") {
  bool Closed = false;
  std::pair<SDL_WindowID, bool*> Watch{42, &Closed};

  SDL_Event Event{};
  Event.type = SDL_EVENT_WINDOW_RESIZED;
  Event.window.windowID = 42;
  CHECK(WatchForClose(&Watch, &Event));
  CHECK_FALSE(Closed);

  // another window's close button is somebody else's business
  Event.type = SDL_EVENT_WINDOW_CLOSE_REQUESTED;
  Event.window.windowID = 7;
  CHECK(WatchForClose(&Watch, &Event));
  CHECK_FALSE(Closed);

  // the watcher never swallows an event: SDL keeps it for everyone else
  Event.window.windowID = 42;
  CHECK(WatchForClose(&Watch, &Event));
  CHECK(Closed);

  // and once closed it stays closed
  Event.type = SDL_EVENT_WINDOW_SHOWN;
  WatchForClose(&Watch, &Event);
  CHECK(Closed);
}

TEST_CASE("RenderSystem - new viewport") {
  RenderSystem* Obj = &RenderSystem::GetInstance();
  Obj->Init();
  CHECK(Obj->CreateViewPort() != nullptr);
}

// SDL2 needed SDL_HINT_WINDOWS_DPI_AWARENESS set to "permonitorv2" for this.
// SDL3 removed the hint and does it itself when the video subsystem starts,
// before Ogre makes its window. Windows only: elsewhere there is no such
// setting to get wrong
#ifdef _WIN32
TEST_CASE("RenderSystem - the process is per monitor (v2) DPI aware once it "
         "is up") {
  RenderSystem::GetInstance().Init();
  CHECK(AreDpiAwarenessContextsEqual(
      GetThreadDpiAwarenessContext(),
      DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2));
}
#endif
