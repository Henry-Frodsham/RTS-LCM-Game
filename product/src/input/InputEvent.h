// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <SDL3/SDL.h>

#include <chrono>
#include <string>
#include <utility>

// raw SDL keyboard events from the poll event loop (see InputListener)
// the event is then translated by an input translator
// example usage:
// SomeQueue.enqueue(RawKBEvent(Event, false))
struct RawKBEvent {
  SDL_KeyboardEvent Key;
  bool KeyUp;

  RawKBEvent(SDL_KeyboardEvent KBKey, bool UpState)
      : Key(KBKey), KeyUp(UpState) {}
};

// raw SDL event for button presses on a pad, also from the poll event loop,
// then translated by an input translator. Button.button is an
// SDL_GamepadButton, so it names the control (SDL_GAMEPAD_BUTTON_SOUTH ...)
// whatever the pad's own numbering. example usage:
// SomeQueue.enqueue(RawButtonEvent(Event, false))
struct RawButtonEvent {
  SDL_GamepadButtonEvent Button;
  bool ButtonUp;
  RawButtonEvent(SDL_GamepadButtonEvent RawButton, bool UpState)
      : Button(RawButton), ButtonUp(UpState) {}
};

// raw mouse movement event generated from the poll event loop
// the contained data is a coordinated based on the relative position of the
// mouse on the screen example usage SomeQueue.enqueue(RawCursorEvent(Event))
struct RawCursorEvent {
  SDL_MouseMotionEvent Cursor;
  explicit RawCursorEvent(SDL_MouseMotionEvent MCursor) : Cursor(MCursor) {}
};

// raw movement of one stick axis on a pad, from the poll event loop. Axis.axis
// is an SDL_GamepadAxis (SDL_GAMEPAD_AXIS_LEFTX ...), never a trigger: those
// arrive as RawTriggerEvent. example usage
// SomeQueue.enqueue(RawAxisEvent(Event))
struct RawAxisEvent {
  SDL_GamepadAxisEvent Axis;
  explicit RawAxisEvent(SDL_GamepadAxisEvent JAxis) : Axis(JAxis) {}
};

// SDL event for mouse buttons e.g mouse4
struct RawMouseButtonEvent {
  SDL_MouseButtonEvent Button;
  bool Released;
  RawMouseButtonEvent(SDL_MouseButtonEvent RawButton, bool IsReleased)
      : Button(RawButton), Released(IsReleased) {}
};
// SDL event for triggers e.g LT and RT (SDL_GAMEPAD_AXIS_LEFT_TRIGGER /
// _RIGHT_TRIGGER). NormalizedValue runs from 0 at rest to 1 pulled fully
struct RawTriggerEvent {
  SDL_GamepadAxisEvent AxisEvent;
  float NormalizedValue;
  RawTriggerEvent(SDL_GamepadAxisEvent AE, float NV)
      : AxisEvent(AE), NormalizedValue(NV) {}
};

struct RawMouseWheelEvent {
  SDL_MouseWheelEvent WheelEvent;
  explicit RawMouseWheelEvent(SDL_MouseWheelEvent WheelEv)
      : WheelEvent(WheelEv) {}
};

// text typed on the keyboard, as SDL composed it (shift, layout and accents
// applied), UTF-8. only sent while something is being typed into
struct RawTextEvent {
  std::string Text;
  explicit RawTextEvent(std::string Typed) : Text(std::move(Typed)) {}
};

struct ReconnectControllerPromptEvent {
  int PositionInQueue;
  explicit ReconnectControllerPromptEvent(int PosInQ)
      : PositionInQueue(PosInQ) {}
};

struct ReconnectControllerSuccessEvent {
  ReconnectControllerSuccessEvent() {}
};
