// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <chrono>
#include <cstdint>

// where the last frame's render time went, in milliseconds. RenderSystem
// fills it in as it draws; the application shows it (Tracy plots, see
// docs/Profiling.md). the UI is split from the rest so its share can be read
struct RenderTimings {
  double QueueMs = 0;     // the render queue's events, overlay edits included
  double UiUpdateMs = 0;  // RmlUi's layout, summed over every context
  double UiRenderMs = 0;  // RmlUi's draw calls handed to bgfx
  int UiDraws = 0;        // the draws RmlUi submitted
  double TotalMs = 0;     // the whole of RenderFrame
};

// how long the graphics card took over a frame, from its own clock. it runs
// behind the CPU, so this is a frame drawn a little earlier: Frame says which
struct GpuTimings {
  uint32_t Frame = 0;
  double SceneMs = 0;  // the globe, units and what lies on the ground
  double UiMs = 0;     // RmlUi's draws. both are summed over every viewport
  double TotalMs() const { return SceneMs + UiMs; }
};

// adds the time between its making and its end to a total
class ScopedAddMs {
 public:
  explicit ScopedAddMs(double* Total)
      : Total(Total), Start(std::chrono::steady_clock::now()) {}
  ~ScopedAddMs() {
    *Total += std::chrono::duration<double, std::milli>(
                  std::chrono::steady_clock::now() - Start)
                  .count();
  }
  ScopedAddMs(const ScopedAddMs&) = delete;
  ScopedAddMs& operator=(const ScopedAddMs&) = delete;

 private:
  double* Total;
  std::chrono::steady_clock::time_point Start;
};
