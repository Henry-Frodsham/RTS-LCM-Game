// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>

// the overlay player ThreadId's UI is in, which is how OverlayController
// finds it
inline std::string PlayerOverlayName(int ThreadId) {
  return "UI_Overlay_" + std::to_string(ThreadId);
}
