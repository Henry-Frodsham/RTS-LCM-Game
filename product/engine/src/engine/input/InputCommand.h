// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>
#include <utility>

#include "engine/input/InputDevice.h"

// the input the UI itself acts on, whatever the game (OverlayController). the
// game's own verbs are in ActionCommand.h

// context around a given action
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

// mouse button or left trigger pressed
struct PressActionCommand {
  ActionContext Context;
  bool Released;

  // a hold repeat, not a new press: the button was already down and this
  // only carries the cursor's new position (a slider drag, a window drag).
  // consumers must not treat it as the press firing again
  bool Repeat;

  explicit PressActionCommand(ActionContext Cntx, bool Release,
                              bool Repeated = false)
      : Context(Cntx), Released(Release), Repeat(Repeated) {}
};

// what typing does to the text entry the player has focused, if any: put
// Text in after what is there, take the last character away (backspace), or
// finish (enter), which unfocuses it. goes to the render side, which owns the
// focus as it owns every other UI hit test
enum class TextEdit { Insert, Erase, Submit };
struct TypedTextCommand {
  int ThreadId;
  TextEdit Edit;
  std::string Text;
  TypedTextCommand(int Thread, TextEdit What, std::string Typed = "")
      : ThreadId(Thread), Edit(What), Text(std::move(Typed)) {}
};
