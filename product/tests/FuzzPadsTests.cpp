// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <SDL3/SDL.h>

#include "engine/core/FuzzRandom.h"
#include "engine/input/FuzzPads.h"

namespace {
// the joysticks SDL lists now
int Listed() {
  SDL_PumpEvents();
  int Count = 0;
  SDL_JoystickID* Ids = SDL_GetJoysticks(&Count);
  SDL_free(Ids);
  return Count;
}
}  // namespace

TEST_CASE("FuzzPads - pads are plugged in to the count asked and unplugged "
          "one at a time, or all at once") {
  REQUIRE(SDL_InitSubSystem(SDL_INIT_JOYSTICK));
  const int Before = Listed();
  {
    FuzzPads Pads;
    CHECK_EQ(Pads.Plug(3), 3);
    CHECK_EQ(Pads.Count(), 3);
    CHECK_EQ(Listed(), Before + 3);
    // asking for fewer than there are plugs in nothing
    CHECK_EQ(Pads.Plug(2), 3);
    Pads.Unplug(0);
    CHECK_EQ(Pads.Count(), 2);
    Pads.Unplug(5);  // no such pad
    CHECK_EQ(Pads.Count(), 2);
    Pads.UnplugAll();
    CHECK_EQ(Pads.Count(), 0);
    CHECK_EQ(Listed(), Before);
    Pads.Plug(1);
  }
  // going out of scope unplugs what is left
  CHECK_EQ(Listed(), Before);
  SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
}

TEST_CASE("FuzzPads - playing and pressing A with no pad or with some is "
          "safe") {
  REQUIRE(SDL_InitSubSystem(SDL_INIT_JOYSTICK));
  FuzzRandom Random(5);
  FuzzPads Pads;
  Pads.Play(&Random);
  Pads.PressA(true);
  Pads.Plug(2);
  for (int Move = 0; Move < 200; ++Move) Pads.Play(&Random);
  Pads.PressA(true);
  Pads.PressA(false);
  CHECK_EQ(Pads.Count(), 2);
  SDL_QuitSubSystem(SDL_INIT_JOYSTICK);
}
