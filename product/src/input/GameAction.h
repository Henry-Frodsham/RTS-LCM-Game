// Copyright (c) 2025 Henry Frodsham
#pragma once

// unifies game input from mouse and keyboard alike, makes managing input in
// actual game logic more manageable
enum GameAction {
  USE,
  CONTXT,
  BACK,
  // open or close the pause menu: escape, or the button in the middle of a
  // pad. not PAUSE, which AppState's unscoped names already have
  TOGGLE_PAUSE,
};
