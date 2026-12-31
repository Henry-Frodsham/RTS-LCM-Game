// Copyright (c) 2026 Henry Frodsham
#include "engine/input/FuzzInput.h"

#include <algorithm>
#include <array>
#include <string>
#include <utility>
#include <vector>

namespace {
constexpr int kButtons = 5;

// keys a player reaches for: letters, digits, the editing keys, the arrows
// and the modifiers. escape is among them, so the pause menu gets its share
SDL_Keycode KeyAt(uint32_t Index) {
  static const std::array<SDL_Keycode, 44> kKeys = {
      SDLK_A,      SDLK_B,    SDLK_C,     SDLK_D,     SDLK_E,
      SDLK_F,      SDLK_G,    SDLK_H,     SDLK_I,     SDLK_J,
      SDLK_K,      SDLK_L,    SDLK_M,     SDLK_N,     SDLK_O,
      SDLK_P,      SDLK_Q,    SDLK_R,     SDLK_S,     SDLK_T,
      SDLK_U,      SDLK_V,    SDLK_W,     SDLK_X,     SDLK_Y,
      SDLK_Z,      SDLK_0,    SDLK_1,     SDLK_5,     SDLK_9,
      SDLK_SPACE,  SDLK_RETURN, SDLK_TAB, SDLK_BACKSPACE, SDLK_DELETE,
      SDLK_LEFT,   SDLK_RIGHT, SDLK_UP,   SDLK_DOWN,  SDLK_LSHIFT,
      SDLK_LCTRL,  SDLK_LALT, SDLK_ESCAPE, SDLK_F1};
  return kKeys[Index % kKeys.size()];
}

// what typing might put in a text box: plain, accented, wide and empty
const char* WordAt(uint32_t Index) {
  static const std::array<const char*, 8> kWords = {
      "a",
      "Rome",
      "New  York",
      "caf\xC3\xA9",
      "\xE6\x97\xA5\xE6\x9C\xAC",
      "\xF0\x9F\x8F\xB0",
      "",
      "<b>&amp;</b> %s %n"};
  return kWords[Index % kWords.size()];
}
}  // namespace

FuzzInput::FuzzInput(uint64_t Seed, SDL_WindowID Window)
    : Random(Seed), WindowId(Window) {}

uint32_t FuzzInput::Roll(uint32_t Below) { return Random.Roll(Below); }

SDL_Event FuzzInput::Base(SDL_EventType Type) const {
  SDL_Event Event;
  SDL_zero(Event);
  Event.type = Type;
  Event.common.timestamp = 0;
  return Event;
}

SDL_Event FuzzInput::Motion(float X, float Y, float Dx, float Dy) const {
  SDL_Event Event = Base(SDL_EVENT_MOUSE_MOTION);
  Event.motion.windowID = WindowId;
  Event.motion.x = X;
  Event.motion.y = Y;
  Event.motion.xrel = Dx;
  Event.motion.yrel = Dy;
  return Event;
}

SDL_Event FuzzInput::Button(Uint8 Which, bool Down) const {
  SDL_Event Event =
      Base(Down ? SDL_EVENT_MOUSE_BUTTON_DOWN : SDL_EVENT_MOUSE_BUTTON_UP);
  Event.button.windowID = WindowId;
  Event.button.button = Which;
  Event.button.down = Down;
  Event.button.clicks = 1;
  Event.button.x = CursorX;
  Event.button.y = CursorY;
  return Event;
}

SDL_Event FuzzInput::Key(SDL_Keycode Code, bool Down) const {
  SDL_Event Event = Base(Down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP);
  Event.key.windowID = WindowId;
  Event.key.key = Code;
  Event.key.scancode = SDL_GetScancodeFromKey(Code, nullptr);
  Event.key.down = Down;
  return Event;
}

std::vector<SDL_Event> FuzzInput::Frame(int Width, int Height) {
  std::vector<SDL_Event> Events;
  Typed.clear();
  const float W = static_cast<float>(std::max(Width, 1));
  const float H = static_cast<float>(std::max(Height, 1));
  const uint32_t Count = 1 + Roll(6);
  for (uint32_t Made = 0; Made < Count; ++Made) {
    const uint32_t Pick = Roll(100);
    if (Pick < 40) {
      // the cursor wanders, or jumps, or is thrown past the window's edge
      const float Dx = static_cast<float>(Roll(41)) - 20.f;
      const float Dy = static_cast<float>(Roll(41)) - 20.f;
      float X = CursorX + Dx;
      float Y = CursorY + Dy;
      if (Roll(10) == 0) {
        X = static_cast<float>(Roll(static_cast<uint32_t>(W)));
        Y = static_cast<float>(Roll(static_cast<uint32_t>(H)));
      } else if (Roll(60) == 0) {
        X = static_cast<float>(Roll(3000)) - 1000.f;
        Y = static_cast<float>(Roll(3000)) - 1000.f;
      }
      CursorX = std::clamp(X, -1000.f, W + 1000.f);
      CursorY = std::clamp(Y, -1000.f, H + 1000.f);
      Events.push_back(Motion(CursorX, CursorY, Dx, Dy));
    } else if (Pick < 60) {
      // a press, a release, or a whole click in one frame
      const uint32_t Which = Roll(10) < 8 ? Roll(3) : Roll(kButtons);
      const uint32_t Bit = 1u << Which;
      const Uint8 Number = static_cast<Uint8>(Which + 1);
      if ((HeldButtons & Bit) != 0) {
        Events.push_back(Button(Number, false));
        HeldButtons &= ~Bit;
      } else if (Roll(2) == 0) {
        Events.push_back(Button(Number, true));
        Events.push_back(Button(Number, false));
      } else {
        Events.push_back(Button(Number, true));
        HeldButtons |= Bit;
      }
    } else if (Pick < 68) {
      SDL_Event Wheel = Base(SDL_EVENT_MOUSE_WHEEL);
      Wheel.wheel.windowID = WindowId;
      Wheel.wheel.y = static_cast<float>(Roll(7)) - 3.f;
      Wheel.wheel.x = Roll(8) == 0 ? static_cast<float>(Roll(3)) - 1.f : 0.f;
      Wheel.wheel.integer_y = static_cast<Sint32>(Wheel.wheel.y);
      Wheel.wheel.direction = Roll(4) == 0 ? SDL_MOUSEWHEEL_FLIPPED
                                           : SDL_MOUSEWHEEL_NORMAL;
      Wheel.wheel.mouse_x = CursorX;
      Wheel.wheel.mouse_y = CursorY;
      Events.push_back(Wheel);
    } else if (Pick < 92) {
      SDL_Keycode Code = KeyAt(Roll(1000));
      // pausing is a rare thing to do
      if (Code == SDLK_ESCAPE && Roll(20) != 0) Code = SDLK_E;
      const auto Held = std::find(HeldKeys.begin(), HeldKeys.end(), Code);
      if (Held != HeldKeys.end()) {
        Events.push_back(Key(Code, false));
        HeldKeys.erase(Held);
      } else if (Roll(2) == 0) {
        Events.push_back(Key(Code, true));
        Events.push_back(Key(Code, false));
      } else {
        Events.push_back(Key(Code, true));
        HeldKeys.push_back(Code);
      }
    } else {
      std::string Words = WordAt(Roll(1000));
      if (Roll(40) == 0) {
        Words.append(300, 'w');
      }
      Typed.push_back(std::move(Words));
      SDL_Event Text = Base(SDL_EVENT_TEXT_INPUT);
      Text.text.windowID = WindowId;
      Text.text.text = Typed.back().c_str();
      Events.push_back(Text);
    }
  }
  return Events;
}

std::vector<SDL_Event> FuzzInput::ClickAt(float X, float Y, bool Left) {
  CursorX = X;
  CursorY = Y;
  const Uint8 Number = Left ? SDL_BUTTON_LEFT : SDL_BUTTON_RIGHT;
  return {Motion(X, Y, 0.f, 0.f), Button(Number, true), Button(Number, false)};
}

std::vector<SDL_Event> FuzzInput::ReleaseAll() {
  std::vector<SDL_Event> Events;
  for (int Which = 0; Which < kButtons; ++Which) {
    if ((HeldButtons & (1u << Which)) != 0) {
      Events.push_back(Button(static_cast<Uint8>(Which + 1), false));
    }
  }
  for (const SDL_Keycode Code : HeldKeys) {
    Events.push_back(Key(Code, false));
  }
  HeldButtons = 0;
  HeldKeys.clear();
  return Events;
}

SDL_Event FuzzInput::MoveTo(float X, float Y) {
  const SDL_Event Event = Motion(X, Y, X - CursorX, Y - CursorY);
  CursorX = X;
  CursorY = Y;
  return Event;
}

SDL_Event FuzzInput::Wheel(float Dy) {
  SDL_Event Event = Base(SDL_EVENT_MOUSE_WHEEL);
  Event.wheel.windowID = WindowId;
  Event.wheel.y = Dy;
  Event.wheel.integer_y = static_cast<Sint32>(Dy);
  Event.wheel.direction = SDL_MOUSEWHEEL_NORMAL;
  Event.wheel.mouse_x = CursorX;
  Event.wheel.mouse_y = CursorY;
  return Event;
}

SDL_Event FuzzInput::Text(const std::string& Words) {
  Typed.push_back(Words);
  SDL_Event Event = Base(SDL_EVENT_TEXT_INPUT);
  Event.text.windowID = WindowId;
  Event.text.text = Typed.back().c_str();
  return Event;
}
