// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "input/InputDevice.h"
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

// context around a given game action
// such as mouse pos and who issued the action
struct ActionContext {
  float MouseX, MouseY;
  bool JustPressed;
  InputDevice* ActioningDevice;
  int ThreadId;
  ActionContext(float X, float Y, bool Pressed, int ThreadNum, InputDevice* Dev)
      : MouseX(X),
        MouseY(Y),
        JustPressed(Pressed),
        ThreadId(ThreadNum),
        ActioningDevice(Dev) {}
};
