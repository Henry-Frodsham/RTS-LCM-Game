// Copyright (c) 2025 Henry Frodsham
#include <doctest/doctest.h>

#include <vector>

#include "engine/input/InputListener.h"
#include "engine/render/RenderSystem.h"
#include "input/InputTranslator.h"

TEST_CASE("InputListener - constructor") { CHECK_NOTHROW(InputListener Obj()); }

// the keyboard and mouse's seat is made while the listener is built, so the
// overseer builds its instance on the first frame
TEST_CASE("InputListener - the keyboard and mouse have a seat once it is "
         "built") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  InputListener Obj(RS.GetSDLWindow());

  const std::vector<Seat*> Seats = Obj.TakeNewSeats();
  REQUIRE(Seats.size() == 1);
  CHECK(Seats[0]->Device->InputType == InputDeviceType::KBM);
  CHECK(Seats[0]->Pad == kKeyboardPad);
}

namespace {
// what a seat's inbox received, by kind
struct SeatInbox {
  EventBus Bus;
  EventQueue Queue{&Bus};
  int Keys = 0;
  int Buttons = 0;
  int Sticks = 0;
  std::vector<float> Triggers;
  std::vector<int> Prompts;
  int Reconnected = 0;
  SeatInbox() {
    Bus.Subscribe<RawKBEvent>([this](const RawKBEvent&) { ++Keys; });
    Bus.Subscribe<RawButtonEvent>([this](const RawButtonEvent&) { ++Buttons; });
    Bus.Subscribe<RawAxisEvent>([this](const RawAxisEvent&) { ++Sticks; });
    Bus.Subscribe<RawTriggerEvent>([this](const RawTriggerEvent& E) {
      Triggers.push_back(E.NormalizedValue);
    });
    Bus.Subscribe<ReconnectControllerPromptEvent>(
        [this](const ReconnectControllerPromptEvent& E) {
          Prompts.push_back(E.PositionInQueue);
        });
    Bus.Subscribe<ReconnectControllerSuccessEvent>(
        [this](const ReconnectControllerSuccessEvent&) { ++Reconnected; });
  }
};

SDL_Event Key() {
  SDL_Event Event{};
  Event.type = SDL_EVENT_KEY_DOWN;
  Event.key.windowID = 0;  // unattributed, which the listener lets through
  Event.key.scancode = SDL_SCANCODE_B;
  Event.key.key = SDLK_B;
  Event.key.down = true;
  return Event;
}

SDL_Event PadButton(PadId Pad, bool Down,
                    SDL_GamepadButton Button = SDL_GAMEPAD_BUTTON_SOUTH) {
  SDL_Event Event{};
  Event.type =
      Down ? SDL_EVENT_GAMEPAD_BUTTON_DOWN : SDL_EVENT_GAMEPAD_BUTTON_UP;
  Event.gbutton.which = static_cast<SDL_JoystickID>(Pad);
  Event.gbutton.button = static_cast<Uint8>(Button);
  Event.gbutton.down = Down;
  return Event;
}

SDL_Event PadAxis(PadId Pad, SDL_GamepadAxis Axis, Sint16 Value) {
  SDL_Event Event{};
  Event.type = SDL_EVENT_GAMEPAD_AXIS_MOTION;
  Event.gaxis.which = static_cast<SDL_JoystickID>(Pad);
  Event.gaxis.axis = static_cast<Uint8>(Axis);
  Event.gaxis.value = Value;
  return Event;
}

SDL_Event PadRemoved(PadId Pad) {
  SDL_Event Event{};
  Event.type = SDL_EVENT_GAMEPAD_REMOVED;
  Event.gdevice.which = static_cast<SDL_JoystickID>(Pad);
  return Event;
}

// a bare key event for the translator, as the listener would hand it over
SDL_KeyboardEvent KeyB() { return Key().key; }

// ids no real pad will have
constexpr PadId kFakePadA = 9001;
constexpr PadId kFakePadB = 9002;
}  // namespace

TEST_CASE("InputListener - keyboard input reaches seat 0's inbox once it has "
         "one, and is dropped quietly before") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  InputListener Obj(RS.GetSDLWindow());
  Seat* Keyboard = Obj.TakeNewSeats().at(0);

  Obj.HandleEvent(Key());

  SeatInbox Inbox;
  Keyboard->Inbox = &Inbox.Queue;
  Obj.HandleEvent(Key());
  Inbox.Queue.Dispatch();
  CHECK_EQ(Inbox.Keys, 1);
}

TEST_CASE("InputListener - a pad joins by pressing, and after being "
         "unplugged its seat goes to the next pad that presses") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  InputListener Obj(RS.GetSDLWindow());
  Obj.TakeNewSeats();
  Obj.OpenSeats();

  // a button coming up joins nothing
  Obj.HandleEvent(PadButton(kFakePadA, false));
  CHECK_EQ(Obj.GetRoster().Seats().size(), 1);

  // the press joins, and is spent doing it. the seat is the game's
  Obj.HandleEvent(PadButton(kFakePadA, true));
  CHECK_EQ(Obj.GetRoster().Seats().size(), 2);
  Obj.CloseSeats();
  const std::vector<Seat*> Joined = Obj.TakeNewSeats();
  REQUIRE(Joined.size() == 1);
  Seat* PadSeat = Joined[0];
  CHECK(PadSeat->Device->InputType == InputDeviceType::CONTROLLER);
  SeatInbox Inbox;
  PadSeat->Inbox = &Inbox.Queue;

  Obj.HandleEvent(PadButton(kFakePadA, true));
  Inbox.Queue.Dispatch();
  CHECK_EQ(Inbox.Buttons, 1);

  // unplugged: parked, and its player is told they're first in the queue
  Obj.HandleEvent(PadRemoved(kFakePadA));
  Inbox.Queue.Dispatch();
  CHECK(PadSeat->IsParked());
  CHECK(Inbox.Prompts == std::vector<int>{1});

  // a different pad's press takes it back, and that press isn't input
  Obj.HandleEvent(PadButton(kFakePadB, true));
  Inbox.Queue.Dispatch();
  CHECK(Obj.TakeNewSeats().empty());
  CHECK(PadSeat->Pad == kFakePadB);
  CHECK_EQ(Inbox.Reconnected, 1);
  CHECK_EQ(Inbox.Buttons, 1);
}

// sticks and triggers arrive as the same SDL event, and the mapping says
// which axis is which, so the listener splits them by name
TEST_CASE("InputListener - a pad's triggers reach its seat as trigger "
         "events, 0 to 1, and its sticks as stick events") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  InputListener Obj(RS.GetSDLWindow());
  Obj.TakeNewSeats();
  Obj.OpenSeats();

  Obj.HandleEvent(PadButton(kFakePadA, true));
  Obj.CloseSeats();
  Seat* PadSeat = Obj.TakeNewSeats().at(0);
  SeatInbox Inbox;
  PadSeat->Inbox = &Inbox.Queue;

  Obj.HandleEvent(PadAxis(kFakePadA, SDL_GAMEPAD_AXIS_RIGHT_TRIGGER, 0));
  Obj.HandleEvent(
      PadAxis(kFakePadA, SDL_GAMEPAD_AXIS_LEFT_TRIGGER, SDL_JOYSTICK_AXIS_MAX));
  Obj.HandleEvent(PadAxis(kFakePadA, SDL_GAMEPAD_AXIS_LEFTX, -20000));
  Obj.HandleEvent(PadAxis(kFakePadA, SDL_GAMEPAD_AXIS_RIGHTY, 20000));
  Inbox.Queue.Dispatch();

  CHECK(Inbox.Triggers == std::vector<float>{0.f, 1.f});
  CHECK_EQ(Inbox.Sticks, 2);
  CHECK(InputListener::NormalizeTrigger(SDL_JOYSTICK_AXIS_MAX / 2) ==
        doctest::Approx(0.5f).epsilon(0.001));
}

TEST_CASE("InputListener - in the lobby only A takes a seat and B gives it "
          "up; in the game B is input") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  InputListener Obj(RS.GetSDLWindow());
  Obj.TakeNewSeats();
  const SeatRoster& Roster = Obj.GetRoster();

  // shut, as on the main menu: nobody joins
  Obj.HandleEvent(PadButton(kFakePadA, true));
  CHECK_EQ(Roster.Seats().size(), 1);

  Obj.OpenSeats();
  Obj.HandleEvent(PadButton(kFakePadA, true, SDL_GAMEPAD_BUTTON_WEST));
  Obj.HandleEvent(PadButton(kFakePadA, true, SDL_GAMEPAD_BUTTON_EAST));
  CHECK_EQ(Roster.Seats().size(), 1);

  Obj.HandleEvent(PadButton(kFakePadA, true));
  Obj.HandleEvent(PadButton(kFakePadB, true));
  REQUIRE(Roster.Seats().size() == 3);
  Obj.HandleEvent(PadButton(kFakePadA, true, SDL_GAMEPAD_BUTTON_EAST));
  REQUIRE(Roster.Seats().size() == 2);
  CHECK_EQ(Roster.SeatOf(kFakePadB)->Index, 1);

  // unplugged in the lobby, the seat goes too
  Obj.HandleEvent(PadRemoved(kFakePadB));
  CHECK_EQ(Roster.Seats().size(), 1);

  // leaving the lobby takes every pad's seat
  Obj.HandleEvent(PadButton(kFakePadA, true));
  REQUIRE(Roster.Seats().size() == 2);
  Obj.ShutSeats();
  CHECK_EQ(Roster.Seats().size(), 1);

  // in the game, B is the seat's input
  Obj.OpenSeats();
  Obj.HandleEvent(PadButton(kFakePadA, true));
  Obj.CloseSeats();
  Seat* PadSeat = Obj.TakeNewSeats().at(0);
  SeatInbox Inbox;
  PadSeat->Inbox = &Inbox.Queue;
  Obj.HandleEvent(PadButton(kFakePadA, true, SDL_GAMEPAD_BUTTON_EAST));
  Inbox.Queue.Dispatch();
  CHECK_EQ(Inbox.Buttons, 1);
  CHECK_EQ(Roster.Seats().size(), 2);
}

namespace {
// a translator for a pad, with the instance inbox GameInstance would give it
struct PadTranslator {
  // the translator builds its reconnect prompt overlay, which needs Ogre up
  bool RenderReady = (RenderSystem::GetInstance().Init(), true);
  InputDevice Device{nullptr, InputDeviceType::CONTROLLER};
  InputTranslator IT{&Device, 100.f, 100.f, 0, {100.f, 100.f}};
  EventBus Bus;
  EventQueue Inbox{&Bus};
  PadTranslator() { IT.Listen(Bus); }

  void Button(SDL_GamepadButton Which, bool Down) {
    Inbox.Enqueue(
        RawButtonEvent(PadButton(kFakePadA, Down, Which).gbutton, !Down));
    Inbox.Dispatch();
  }
  void Trigger(SDL_GamepadAxis Which, float Pulled) {
    SDL_Event Event = PadAxis(kFakePadA, Which, 0);
    Inbox.Enqueue(RawTriggerEvent(Event.gaxis, Pulled));
    Inbox.Dispatch();
  }
};
}  // namespace

// SDL names a pad's controls by where they sit, so the same button does the
// same thing on every pad: no per pad lookup to get wrong
TEST_CASE("InputTranslator - a pad's face buttons, Y and left trigger do the "
         "same on every pad") {
  PadTranslator Pad;

  Pad.Button(SDL_GAMEPAD_BUTTON_SOUTH, true);
  CHECK(Pad.IT.HasAction(GameAction::USE));
  Pad.Button(SDL_GAMEPAD_BUTTON_SOUTH, false);
  CHECK_FALSE(Pad.IT.HasAction(GameAction::USE));

  Pad.Button(SDL_GAMEPAD_BUTTON_EAST, true);
  CHECK(Pad.IT.HasAction(GameAction::BACK));
  Pad.Button(SDL_GAMEPAD_BUTTON_WEST, true);
  CHECK(Pad.IT.HasAction(GameAction::CONTXT));

  CHECK_FALSE(Pad.IT.HoldingAdditiveSelect());
  Pad.Button(SDL_GAMEPAD_BUTTON_NORTH, true);
  CHECK(Pad.IT.HoldingAdditiveSelect());
  Pad.Button(SDL_GAMEPAD_BUTTON_NORTH, false);
  CHECK_FALSE(Pad.IT.HoldingAdditiveSelect());

  CHECK_FALSE(Pad.IT.HoldingRMBorLT());
  Pad.Trigger(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 0.8f);
  CHECK(Pad.IT.HoldingRMBorLT());
  Pad.Trigger(SDL_GAMEPAD_AXIS_LEFT_TRIGGER, 0.f);
  CHECK_FALSE(Pad.IT.HoldingRMBorLT());
}

TEST_CASE("InputListener - succesful translation") {
  RenderSystem& RS = RenderSystem::GetInstance();
  InputListener Obj = InputListener(RS.GetSDLWindow());
  InputDevice MockDevice(nullptr, InputDeviceType::KBM);

  InputTranslator IT = InputTranslator(&MockDevice, 0.f, 0.f, 0, {0.f, 0.f});

  // the instance's inbox, as GameInstance builds it
  EventBus InstanceBus;
  EventQueue Inbox(&InstanceBus);
  IT.Listen(InstanceBus);

  // InputListener forwards events directly from sdl so just mock that behaviour

  SDL_KeyboardEvent MockEvent = KeyB();

  Inbox.Enqueue(RawKBEvent(MockEvent, false));

  Inbox.Dispatch();

  CHECK(IT.GetNumPressedKeys() != 0);  // NOLINT [readability/check]
}

TEST_CASE(
    "InputListener - succesful erasure of key press when the key is released") {
  RenderSystem& RS = RenderSystem::GetInstance();
  InputListener Obj = InputListener(RS.GetSDLWindow());
  InputDevice MockDevice(nullptr, InputDeviceType::KBM);

  InputTranslator IT = InputTranslator(&MockDevice, 0.f, 0.f, 0, {0.f, 0.f});

  // the instance's inbox, as GameInstance builds it
  EventBus InstanceBus;
  EventQueue Inbox(&InstanceBus);
  IT.Listen(InstanceBus);

  // InputListener forwards events directly from sdl so just mock that behaviour

  SDL_KeyboardEvent MockEvent = KeyB();

  Inbox.Enqueue(RawKBEvent(MockEvent, false));

  Inbox.Dispatch();

  CHECK(IT.GetNumPressedKeys() != 0);  // NOLINT [readability/check]

  Inbox.Enqueue(RawKBEvent(MockEvent, true));

  Inbox.Dispatch();

  CHECK(IT.GetNumPressedKeys() == 0);  // NOLINT [readability/check]
}
