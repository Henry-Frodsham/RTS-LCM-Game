// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cstring>
#include <string>
#include <vector>

#include "engine/input/FuzzInput.h"

namespace {
// what a run of frames made, as comparable text
std::string Played(uint64_t Seed, int Frames, int Width, int Height) {
  FuzzInput Fuzz(Seed, 7);
  std::string Log;
  for (int Frame = 0; Frame < Frames; ++Frame) {
    for (const SDL_Event& Event : Fuzz.Frame(Width, Height)) {
      Log += std::to_string(Event.type) + ":";
      if (Event.type == SDL_EVENT_MOUSE_MOTION) {
        Log += std::to_string(Event.motion.x) + "," +
               std::to_string(Event.motion.y);
      } else if (Event.type == SDL_EVENT_KEY_DOWN ||
                 Event.type == SDL_EVENT_KEY_UP) {
        Log += std::to_string(Event.key.key);
      } else if (Event.type == SDL_EVENT_TEXT_INPUT) {
        Log += Event.text.text;
      } else if (Event.type == SDL_EVENT_MOUSE_BUTTON_DOWN ||
                 Event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
        Log += std::to_string(Event.button.button);
      }
      Log += ";";
    }
  }
  return Log;
}
}  // namespace

TEST_CASE("FuzzInput - a seed plays the same game every time") {
  CHECK_EQ(Played(5, 200, 1280, 720), Played(5, 200, 1280, 720));
  CHECK_NE(Played(5, 200, 1280, 720), Played(6, 200, 1280, 720));
}

TEST_CASE("FuzzInput - every event is for the window and at least one is "
          "made a frame") {
  FuzzInput Fuzz(1, 7);
  for (int Frame = 0; Frame < 500; ++Frame) {
    const std::vector<SDL_Event> Events = Fuzz.Frame(800, 600);
    CHECK_FALSE(Events.empty());
    for (const SDL_Event& Event : Events) {
      switch (Event.type) {
        case SDL_EVENT_MOUSE_MOTION:
          CHECK_EQ(Event.motion.windowID, 7u);
          break;
        case SDL_EVENT_KEY_DOWN:
        case SDL_EVENT_KEY_UP:
          CHECK_EQ(Event.key.windowID, 7u);
          break;
        case SDL_EVENT_TEXT_INPUT:
          CHECK_EQ(Event.text.windowID, 7u);
          CHECK_NE(Event.text.text, nullptr);
          break;
        default:
          break;
      }
    }
  }
}

TEST_CASE("FuzzInput - an empty or tiny window is no trouble") {
  FuzzInput Fuzz(2, 0);
  for (const int Size : {0, 1, -5}) {
    for (int Frame = 0; Frame < 50; ++Frame) {
      CHECK_FALSE(Fuzz.Frame(Size, Size).empty());
    }
  }
}

TEST_CASE("FuzzInput - ReleaseAll lets go of whatever is held, once") {
  FuzzInput Fuzz(3, 7);
  int Down = 0;
  int Up = 0;
  for (int Frame = 0; Frame < 300; ++Frame) {
    for (const SDL_Event& Event : Fuzz.Frame(800, 600)) {
      const bool Press = Event.type == SDL_EVENT_KEY_DOWN ||
                         Event.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
      const bool Release = Event.type == SDL_EVENT_KEY_UP ||
                           Event.type == SDL_EVENT_MOUSE_BUTTON_UP;
      Down += Press ? 1 : 0;
      Up += Release ? 1 : 0;
    }
  }
  for (const SDL_Event& Event : Fuzz.ReleaseAll()) {
    CHECK((Event.type == SDL_EVENT_KEY_UP ||
           Event.type == SDL_EVENT_MOUSE_BUTTON_UP));
    ++Up;
  }
  CHECK_EQ(Down, Up);
  CHECK(Fuzz.ReleaseAll().empty());
}

TEST_CASE("FuzzInput - Roll stays below its bound, and 0 gives 0") {
  FuzzInput Fuzz(4, 7);
  CHECK_EQ(Fuzz.Roll(0), 0u);
  for (int Count = 0; Count < 1000; ++Count) {
    CHECK_LT(Fuzz.Roll(10), 10u);
  }
}

TEST_CASE("FuzzInput - ClickAt moves to the point and presses and releases "
          "there, with the button asked for") {
  FuzzInput Fuzz(8, 7);
  const std::vector<SDL_Event> Left = Fuzz.ClickAt(120.f, 45.f);
  REQUIRE_EQ(Left.size(), 3u);
  CHECK_EQ(Left[0].type, SDL_EVENT_MOUSE_MOTION);
  CHECK_EQ(Left[0].motion.x, 120.f);
  CHECK_EQ(Left[0].motion.y, 45.f);
  CHECK_EQ(Left[1].type, SDL_EVENT_MOUSE_BUTTON_DOWN);
  CHECK_EQ(Left[1].button.button, SDL_BUTTON_LEFT);
  CHECK_EQ(Left[1].button.x, 120.f);
  CHECK_EQ(Left[2].type, SDL_EVENT_MOUSE_BUTTON_UP);
  CHECK_EQ(Fuzz.ClickAt(1.f, 2.f, false)[1].button.button, SDL_BUTTON_RIGHT);
  // nothing is left held by it
  CHECK(Fuzz.ReleaseAll().empty());
}
