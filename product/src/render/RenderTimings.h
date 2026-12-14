// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <chrono>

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
