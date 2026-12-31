// Copyright (c) 2025 Henry Frodsham
#include <doctest/doctest.h>

#ifdef _WIN32
#include <Windows.h>
#endif

#include <optional>
#include <utility>

#include "engine/render/RenderSystem.h"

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

TEST_CASE("RenderSystem - the graphics card is timed in any build, beside the "
         "overlay or without it") {
  CHECK_EQ(BgfxDebugFlags(false, true), BGFX_DEBUG_PROFILER);
  CHECK_EQ(BgfxDebugFlags(true, true),
           BgfxDebugFlags(true) | BGFX_DEBUG_PROFILER);
}

TEST_CASE("ReadGpuTimings - splits the scene from the UI over every viewport") {
  bgfx::ViewStats Views[4] = {};
  for (uint16_t Index = 0; Index < 4; ++Index) Views[Index].view = Index;
  Views[0].gpuTimeBegin = 1000;
  Views[0].gpuTimeEnd = 3000;
  Views[1].gpuTimeBegin = 3000;
  Views[1].gpuTimeEnd = 3500;
  Views[2].gpuTimeBegin = 3500;
  Views[2].gpuTimeEnd = 4500;
  // a view whose end isn't in yet counts for nothing, not less than nothing
  Views[3].gpuTimeBegin = 4500;
  bgfx::Stats Stats = {};
  Stats.gpuTimerFreq = 1000000;
  // the whole frame's own times, idling included, are left out of it
  Stats.gpuTimeBegin = 1000;
  Stats.gpuTimeEnd = 90000;
  Stats.gpuFrameNum = 7;
  Stats.numViews = 4;
  Stats.viewStats = Views;
  const std::optional<GpuTimings> Times = ReadGpuTimings(Stats);
  REQUIRE(Times.has_value());
  CHECK_EQ(Times->Frame, 7u);
  CHECK(Times->TotalMs() == doctest::Approx(3.5));
  CHECK(Times->SceneMs == doctest::Approx(3.0));
  CHECK(Times->UiMs == doctest::Approx(0.5));
}

TEST_CASE("ReadGpuTimings - nothing where the card gave no times") {
  bgfx::ViewStats View = {};
  View.gpuTimeBegin = 1;
  View.gpuTimeEnd = 2;
  bgfx::Stats Good = {};
  Good.gpuTimerFreq = 1000;
  Good.numViews = 1;
  Good.viewStats = &View;
  REQUIRE(ReadGpuTimings(Good).has_value());

  bgfx::Stats NoClock = Good;
  NoClock.gpuTimerFreq = 0;
  CHECK_FALSE(ReadGpuTimings(NoClock).has_value());
  bgfx::Stats NoViews = Good;
  NoViews.numViews = 0;
  CHECK_FALSE(ReadGpuTimings(NoViews).has_value());
  // a view timed, but no frame of it finished
  View.gpuTimeEnd = View.gpuTimeBegin;
  CHECK_FALSE(ReadGpuTimings(Good).has_value());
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
