// Copyright (c) 2025 Henry Frodsham
#include <doctest/doctest.h>

#include <vector>

#include "InputListener.h"
#include "InputTranslator.h"
#include "RenderSystem.h"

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
  std::vector<int> Prompts;
  int Reconnected = 0;
  SeatInbox() {
    Bus.Subscribe<RawKBEvent>([this](const RawKBEvent&) { ++Keys; });
    Bus.Subscribe<RawButtonEvent>([this](const RawButtonEvent&) { ++Buttons; });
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
  Event.type = SDL_KEYDOWN;
  Event.key.windowID = 0;  // unattributed, which the listener lets through
  Event.key.keysym.scancode = SDL_SCANCODE_B;
  Event.key.keysym.sym = SDLK_b;
  return Event;
}

SDL_Event PadButton(PadId Pad, bool Down) {
  SDL_Event Event{};
  Event.type = Down ? SDL_JOYBUTTONDOWN : SDL_JOYBUTTONUP;
  Event.jbutton.which = Pad;
  Event.jbutton.button = 0;
  Event.jbutton.state = Down ? SDL_PRESSED : SDL_RELEASED;
  return Event;
}

SDL_Event PadRemoved(PadId Pad) {
  SDL_Event Event{};
  Event.type = SDL_JOYDEVICEREMOVED;
  Event.jdevice.which = Pad;
  return Event;
}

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
  CHECK(Inbox.Keys == 1);
}

TEST_CASE("InputListener - a pad joins by pressing, and after being "
         "unplugged its seat goes to the next pad that presses") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  InputListener Obj(RS.GetSDLWindow());
  Obj.TakeNewSeats();

  // a button coming up joins nothing
  Obj.HandleEvent(PadButton(kFakePadA, false));
  CHECK(Obj.TakeNewSeats().empty());

  // the press joins, and is spent doing it
  Obj.HandleEvent(PadButton(kFakePadA, true));
  const std::vector<Seat*> Joined = Obj.TakeNewSeats();
  REQUIRE(Joined.size() == 1);
  Seat* PadSeat = Joined[0];
  CHECK(PadSeat->Device->InputType == InputDeviceType::CONTROLLER);
  SeatInbox Inbox;
  PadSeat->Inbox = &Inbox.Queue;

  Obj.HandleEvent(PadButton(kFakePadA, true));
  Inbox.Queue.Dispatch();
  CHECK(Inbox.Buttons == 1);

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
  CHECK(Inbox.Reconnected == 1);
  CHECK(Inbox.Buttons == 1);
}

TEST_CASE("InputListener - succesful translation") {
  RenderSystem& RS = RenderSystem::GetInstance();
  InputListener Obj = InputListener(RS.GetSDLWindow());
  InputDevice* MockDevice = new InputDevice(nullptr, InputDeviceType::KBM);

  InputTranslator IT = InputTranslator(MockDevice, 0.f, 0.f, 0, {0.f, 0.f});

  // the instance's inbox, as GameInstance builds it
  EventBus InstanceBus;
  EventQueue Inbox(&InstanceBus);
  IT.Listen(InstanceBus);

  // InputListener forwards events directly from sdl so just mock that behaviour

  // mimic an extremely bare event
  SDL_KeyboardEvent MockEvent = SDL_KeyboardEvent{
      0, 0, 0, 0,
      0, 0, 0, SDL_Keysym{SDL_Scancode::SDL_SCANCODE_B, SDL_KeyCode::SDLK_b}};

  Inbox.Enqueue(RawKBEvent(MockEvent, false));

  Inbox.Dispatch();

  CHECK(IT.GetNumPressedKeys() != 0);  // NOLINT [readability/check]
}

TEST_CASE(
    "InputListener - succesful erasure of key press when the key is released") {
  RenderSystem& RS = RenderSystem::GetInstance();
  InputListener Obj = InputListener(RS.GetSDLWindow());
  InputDevice* MockDevice = new InputDevice(nullptr, InputDeviceType::KBM);

  InputTranslator IT = InputTranslator(MockDevice, 0.f, 0.f, 0, {0.f, 0.f});

  // the instance's inbox, as GameInstance builds it
  EventBus InstanceBus;
  EventQueue Inbox(&InstanceBus);
  IT.Listen(InstanceBus);

  // InputListener forwards events directly from sdl so just mock that behaviour

  // mimic an extremely bare event
  SDL_KeyboardEvent MockEvent = SDL_KeyboardEvent{
      0, 0, 0, 0,
      0, 0, 0, SDL_Keysym{SDL_Scancode::SDL_SCANCODE_B, SDL_KeyCode::SDLK_b}};

  Inbox.Enqueue(RawKBEvent(MockEvent, false));

  Inbox.Dispatch();

  CHECK(IT.GetNumPressedKeys() != 0);  // NOLINT [readability/check]

  Inbox.Enqueue(RawKBEvent(MockEvent, true));

  Inbox.Dispatch();

  CHECK(IT.GetNumPressedKeys() == 0);  // NOLINT [readability/check]
}
