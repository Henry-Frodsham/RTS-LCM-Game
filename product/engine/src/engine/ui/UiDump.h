// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <nlohmann/json.hpp>

#include "engine/ui/OverlayController.h"

// the UI as a watcher outside the game can read it (tools/watch_state.py
// --ui): each overlay's elements that show, or that RmlUi draws, with the
// box the model gives each against the box RmlUi laid out (both in the
// viewport's relative space), and whether the two agree on its showing. an
// element that doesn't has "diverged": true. the overlay's trail (the last
// things it was told to do, with the frame each came in on) comes with it.
// what is pinned to the globe (banners, health bars) is counted, not listed.
// main thread only, as RmlUi is
nlohmann::json DumpUi(const OverlayController& Overlays);
