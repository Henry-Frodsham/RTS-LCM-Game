// Copyright (c) 2026 Henry Frodsham
#pragma once

// where the game's screen puts its fixed parts

// the bar along the top of the game's screen (PlayerUI), in viewport heights.
// anything else drawn at the top of the screen sits below it
inline constexpr float kTopBarHeight = 0.04f;
// the city management tab's right edge, and the middle across of the
// space right of it, where the windows it opens are centred, clear of it
inline constexpr float kCityTabRight = 0.23f;
inline constexpr float kWindowsCentreX = (kCityTabRight + 1.f) * 0.5f;
