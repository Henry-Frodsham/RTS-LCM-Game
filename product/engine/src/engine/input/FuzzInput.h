// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <SDL3/SDL.h>

#include <cstdint>
#include <deque>   // NOLINT(build/include_order)
#include <string>  // NOLINT(build/include_order)
#include <vector>  // NOLINT(build/include_order)

#include "engine/core/FuzzRandom.h"

// random keyboard and mouse play for the stability sweep (--fuzz SEED): the
// events a frantic player might make, as SDL events handed to
// InputListener::HandleEvent. a pure function of the seed and the window
// sizes it is given, so a crash found with a seed can be played again
class FuzzInput {
 public:
  FuzzInput(uint64_t Seed, SDL_WindowID Window);

  // one frame's events for a window of Width x Height. the text events point
  // at strings this keeps until the next call
  std::vector<SDL_Event> Frame(int Width, int Height);

  // a number from 0 to Below - 1. the same generator the events come from, so
  // whatever else the sweep decides at random replays with the seed too
  uint32_t Roll(uint32_t Below);
  FuzzRandom* Dice() { return &Random; }

  // the cursor to (X, Y), pixels, and a click there with a button: the way
  // to press what is on screen rather than hope to land on it
  std::vector<SDL_Event> ClickAt(float X, float Y, bool Left = true);

  // releases whatever is held down, for a sweep that is changing screens
  std::vector<SDL_Event> ReleaseAll();

  // single events, for what drives the game from outside (tools/drive.py):
  // the cursor moves to (X, Y), a button or key goes down or up, the wheel
  // turns, text is typed
  SDL_Event MoveTo(float X, float Y);
  SDL_Event Button(Uint8 Which, bool Down) const;
  SDL_Event Key(SDL_Keycode Code, bool Down) const;
  SDL_Event Wheel(float Dy);
  SDL_Event Text(const std::string& Words);

 private:
  SDL_Event Base(SDL_EventType Type) const;
  SDL_Event Motion(float X, float Y, float Dx, float Dy) const;

  FuzzRandom Random;
  SDL_WindowID WindowId;
  float CursorX = 0.f;
  float CursorY = 0.f;
  // bit n set: mouse button n + 1 is down
  uint32_t HeldButtons = 0;
  std::vector<SDL_Keycode> HeldKeys;
  std::deque<std::string> Typed;
};
