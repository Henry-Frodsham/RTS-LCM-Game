// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <SDL3/SDL.h>

#include <vector>

#include "engine/core/FuzzRandom.h"

// virtual gamepads for the stability sweep (--fuzz): plugged in, pressed,
// pushed and unplugged through SDL's own virtual joystick API, so what they
// do arrives as the same events a real pad's would, seat claiming and parked
// seats included. main thread only, with the pads' SDL subsystem started
class FuzzPads {
 public:
  ~FuzzPads() { UnplugAll(); }

  // plugs in pads until there are Count. how many are plugged in, which may
  // be fewer if SDL wouldn't make one
  int Plug(int Count);
  // unplugs the Index'th pad plugged in, if there is one
  void Unplug(std::size_t Index);
  void UnplugAll();
  int Count() const { return static_cast<int>(Pads.size()); }

  // one press, release or push on a random pad, if there is one
  void Play(FuzzRandom* Random);
  // the A button of every pad, down or up: what joins a seat in the lobby
  void PressA(bool Down);

 private:
  struct Pad {
    SDL_JoystickID Id;
    SDL_Joystick* Joystick;
  };
  std::vector<Pad> Pads;
};
