// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <variant>
#include <vector>

#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/input/InputEvent.h"
#include "engine/render/RenderSystem.h"
#include "input/InputTranslator.h"

// the pause button is escape on a keyboard (KeyBindPause) and the guide
// button in the middle of a pad. it is an instance action, handed up to the
// main thread, which toggles the pause menu

namespace {
// a translator with the instance inbox GameInstance would give it
struct Translator {
  bool RenderReady = (RenderSystem::GetInstance().Init(), true);
  InputDevice Device;
  InputTranslator IT;
  EventBus Bus;
  EventQueue Inbox{&Bus};
  Translator(InputDeviceType Type, int Thread)
      : Device(nullptr, Type), IT(&Device, 100.f, 100.f, Thread,
                                  {100.f, 100.f}) {
    IT.Listen(Bus);
  }

  void Key(SDL_Keycode Code, bool Down) {
    SDL_KeyboardEvent Event{};
    Event.type = Down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    Event.key = Code;
    Event.down = Down;
    Inbox.Enqueue(RawKBEvent(Event, !Down));
    Inbox.Dispatch();
  }
  void Button(SDL_GamepadButton Which, bool Down) {
    SDL_GamepadButtonEvent Event{};
    Event.type =
        Down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
    Event.button = static_cast<Uint8>(Which);
    Event.down = Down;
    Inbox.Enqueue(RawButtonEvent(Event, !Down));
    Inbox.Dispatch();
  }

  // the pause commands taken this frame, and the thread each names
  std::vector<int> TakePauses() {
    std::vector<int> Threads;
    for (const InstanceAction& Action : IT.TakeActions()) {
      if (const auto* Pause = std::get_if<PauseActionCommand>(&Action)) {
        Threads.push_back(Pause->Context.ThreadId);
      }
    }
    return Threads;
  }
};
}  // namespace

TEST_CASE("Pause - escape pauses once a press, however long it is held") {
  Translator Keyboard(InputDeviceType::KBM, 781);

  Keyboard.Key(SDLK_ESCAPE, true);
  CHECK(Keyboard.IT.HasAction(GameAction::TOGGLE_PAUSE));
  CHECK(Keyboard.TakePauses() == std::vector<int>{781});

  // SDL repeats a held key
  Keyboard.Key(SDLK_ESCAPE, true);
  Keyboard.Key(SDLK_ESCAPE, true);
  CHECK(Keyboard.TakePauses().empty());

  Keyboard.Key(SDLK_ESCAPE, false);
  CHECK_FALSE(Keyboard.IT.HasAction(GameAction::TOGGLE_PAUSE));
  CHECK(Keyboard.TakePauses().empty());

  // the next press is the next toggle
  Keyboard.Key(SDLK_ESCAPE, true);
  CHECK(Keyboard.TakePauses() == std::vector<int>{781});
}

TEST_CASE("Pause - no other key pauses, and escape is nothing else") {
  Translator Keyboard(InputDeviceType::KBM, 782);
  for (const SDL_Keycode Other : {SDLK_Q, SDLK_E, SDLK_R, SDLK_P, SDLK_SPACE}) {
    CAPTURE(Other);
    Keyboard.Key(Other, true);
    Keyboard.Key(Other, false);
  }
  CHECK(Keyboard.TakePauses().empty());

  Keyboard.Key(SDLK_ESCAPE, true);
  const std::vector<InstanceAction> Actions = Keyboard.IT.TakeActions();
  REQUIRE_EQ(Actions.size(), 1);
  CHECK(std::holds_alternative<PauseActionCommand>(Actions[0]));
  CHECK_FALSE(Keyboard.IT.HasAction(GameAction::BACK));
}

TEST_CASE("Pause - a pad pauses with the guide button in its middle, not "
          "start or back") {
  Translator Pad(InputDeviceType::CONTROLLER, 783);

  Pad.Button(SDL_GAMEPAD_BUTTON_START, true);
  Pad.Button(SDL_GAMEPAD_BUTTON_BACK, true);
  CHECK(Pad.TakePauses().empty());

  Pad.Button(SDL_GAMEPAD_BUTTON_GUIDE, true);
  CHECK(Pad.IT.HasAction(GameAction::TOGGLE_PAUSE));
  CHECK(Pad.TakePauses() == std::vector<int>{783});
  Pad.Button(SDL_GAMEPAD_BUTTON_GUIDE, false);
  CHECK_FALSE(Pad.IT.HasAction(GameAction::TOGGLE_PAUSE));
  Pad.Button(SDL_GAMEPAD_BUTTON_GUIDE, true);
  CHECK(Pad.TakePauses() == std::vector<int>{783});
}
