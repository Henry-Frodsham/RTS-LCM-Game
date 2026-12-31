// Copyright (c) 2025 Henry Frodsham
#include "engine/input/InputListener.h"

#include <algorithm>
#include <string>
#include <vector>

InputListener::InputListener(SDL_Window* Window)
    : InputErrorReporter(), Roster(), SdlWindow(Window) {
  if (SdlWindow != nullptr) {
    SdlWindowId = SDL_GetWindowID(SdlWindow);
  }

  // RenderSystem starts the gamepad subsystem with video. starting it again
  // only counts another reference, so this covers a listener built without
  // one (the tests) rather than duplicating it
  if (SDL_WasInit(SDL_INIT_GAMEPAD) == 0) {
    if (!SDL_InitSubSystem(SDL_INIT_GAMEPAD)) {
      InputErrorReporter.Report(ErrorDetail::CreateError(
          ErrorCode::SDL_CONTROLLER_FAILED_INIT,
          fmt::format("the SDL gamepad subsystem failed to init, no pad can "
                      "join. SDL reported: {}",
                      SDL_GetError())));
    }
  }

  DeviceSetup();
}

void InputListener::Update() {
  SDL_Event Event;
  while (SDL_PollEvent(&Event)) {
    HandleEvent(Event);
  }
}

void InputListener::HandleEvent(const SDL_Event& Event) {
  // SDL reports pads coming and going as events, including those already
  // plugged in when the gamepad subsystem started
  if (Event.type == SDL_EVENT_GAMEPAD_ADDED) {
    OnPadAdded(Event.gdevice.which);
    return;
  }
  if (Event.type == SDL_EVENT_GAMEPAD_REMOVED) {
    OnPadRemoved(static_cast<PadId>(Event.gdevice.which));
    return;
  }

  PadId Pad = kKeyboardPad;
  bool IsPress = false;
  if (!RouteEvent(Event, &Pad, &IsPress)) {
    return;
  }
  if (!EventBelongsToWindow(Event)) {
    return;
  }

  if (IsPress && !Roster.IsClosed() && LobbyPress(Event, Pad)) {
    return;
  }

  // the serial is only worth asking SDL for when the press may claim a seat
  const bool MayClaim = IsPress && Roster.SeatOf(Pad) == nullptr;
  const SeatRoster::Routing Routed =
      Roster.Route(Pad, IsPress, MayClaim ? PadSerial(Pad) : std::string());
  if (Routed.Target == nullptr) {
    return;  // a pad without a seat that isn't pressing to join one
  }
  if (Routed.What != SeatRoster::Change::None) {
    // the press that claims a seat is spent claiming it
    TakeSeat(Routed, Pad);
    return;
  }
  if (Routed.Target->Inbox == nullptr) {
    // the seat's instance is built by the overseer later this frame. its
    // input until then has nowhere to go and isn't an error
    return;
  }
  PublishEvent(Event, Routed.Target->Inbox);
}

// decides which pad an SDL event came from, and whether it was a press
// returns false when the event type isnt one this class routes to a seat
bool InputListener::RouteEvent(const SDL_Event& Event, PadId* OutPad,
                               bool* OutIsPress) {
  *OutIsPress = false;
  switch (Event.type) {
    // the keyboard and mouse are one device here, the roster pins it to
    // seat 0
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
    case SDL_EVENT_MOUSE_MOTION:
    case SDL_EVENT_MOUSE_WHEEL:
    case SDL_EVENT_TEXT_INPUT:
      *OutPad = kKeyboardPad;
      return true;

    // the gamepad events only, not the raw joystick events SDL also sends
    // for an open pad
    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
      *OutPad = static_cast<PadId>(Event.gbutton.which);
      *OutIsPress = true;
      return true;
    case SDL_EVENT_GAMEPAD_BUTTON_UP:
      *OutPad = static_cast<PadId>(Event.gbutton.which);
      return true;

    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
      *OutPad = static_cast<PadId>(Event.gaxis.which);
      return true;

    default:
      return false;
  }
}

// keyboard and mouse events are window scoped, gamepad events arent.
// a windowID of 0 means SDL couldnt attribute the event, so let it through
// rather than dropping input
bool InputListener::EventBelongsToWindow(const SDL_Event& Event) const {
  if (SdlWindowId == 0) {
    return true;
  }

  SDL_WindowID EventWindow = 0;
  switch (Event.type) {
    case SDL_EVENT_KEY_DOWN:
    case SDL_EVENT_KEY_UP:
      EventWindow = Event.key.windowID;
      break;
    case SDL_EVENT_MOUSE_BUTTON_DOWN:
    case SDL_EVENT_MOUSE_BUTTON_UP:
      EventWindow = Event.button.windowID;
      break;
    case SDL_EVENT_MOUSE_MOTION:
      EventWindow = Event.motion.windowID;
      break;
    case SDL_EVENT_MOUSE_WHEEL:
      EventWindow = Event.wheel.windowID;
      break;
    case SDL_EVENT_TEXT_INPUT:
      EventWindow = Event.text.windowID;
      break;
    default:
      return true;
  }

  return EventWindow == 0 || EventWindow == SdlWindowId;
}

void InputListener::PublishEvent(const SDL_Event& Event,
                                 EventQueue* QueueToNotify) {
  switch (Event.type) {
    case SDL_EVENT_KEY_DOWN:
      QueueToNotify->Enqueue(RawKBEvent{Event.key, false});
      break;

    case SDL_EVENT_KEY_UP:
      QueueToNotify->Enqueue(RawKBEvent{Event.key, true});
      break;

    case SDL_EVENT_GAMEPAD_BUTTON_DOWN:
      QueueToNotify->Enqueue(RawButtonEvent{Event.gbutton, false});
      break;

    case SDL_EVENT_GAMEPAD_BUTTON_UP:
      QueueToNotify->Enqueue(RawButtonEvent{Event.gbutton, true});
      break;

    case SDL_EVENT_MOUSE_MOTION:
      QueueToNotify->Enqueue(RawCursorEvent{Event.motion});
      break;

    case SDL_EVENT_MOUSE_WHEEL:
      QueueToNotify->Enqueue(RawMouseWheelEvent{Event.wheel});
      break;

    case SDL_EVENT_MOUSE_BUTTON_DOWN:
      QueueToNotify->Enqueue(RawMouseButtonEvent{Event.button, false});
      break;

    case SDL_EVENT_MOUSE_BUTTON_UP:
      QueueToNotify->Enqueue(RawMouseButtonEvent{Event.button, true});
      break;

    case SDL_EVENT_TEXT_INPUT:
      if (Event.text.text != nullptr) {
        QueueToNotify->Enqueue(RawTextEvent{Event.text.text});
      }
      break;

    // sticks and triggers both arrive as axis motion. the mapping names
    // which is which, so there's nothing to guess
    case SDL_EVENT_GAMEPAD_AXIS_MOTION:
      if (IsTriggerAxis(Event.gaxis.axis)) {
        QueueToNotify->Enqueue(
            RawTriggerEvent{Event.gaxis, NormalizeTrigger(Event.gaxis.value)});
      } else {
        QueueToNotify->Enqueue(RawAxisEvent{Event.gaxis});
      }
      break;

    default:
      break;
  }
}

void InputListener::OnPadAdded(SDL_JoystickID Id) {
  OpenPad(Id);
  // a pad without a seat shows no player, whatever it showed last time
  ShowPlayerOnPad(SDL_GetGamepadFromID(Id), -1);
  const char* Name = SDL_GetGamepadNameForID(Id);
  InputErrorReporter.Report(ErrorDetail::CreateError(
      ErrorCode::SDL_CONTOLLER_CONNECT,
      fmt::format("\"{}\" was plugged in (pad {}). it joins, or takes back a "
                  "parked seat, when it presses a button",
                  Name != nullptr ? Name : "unknown pad", Id)));
}

void InputListener::OnPadRemoved(PadId Pad) {
  Seat* Parked = Roster.Unplug(Pad);

  // the parked seat's device stops pointing at the pad before it is closed.
  // the listener opened it once (OpenPad), so one close frees it
  if (Parked != nullptr) {
    Parked->Device->Controller = nullptr;
  }
  if (SDL_Gamepad* Gamepad = PadFor(Pad)) {
    SDL_CloseGamepad(Gamepad);
  }

  if (Parked == nullptr) {
    // it held no seat, or held one in the lobby, which has gone
    ShowSeatsOnPads();
    return;
  }
  InputErrorReporter.Report(ErrorDetail::CreateError(
      ErrorCode::SDL_CONTOLLER_CONNECT,
      fmt::format("the pad driving seat {} was unplugged. the seat is parked "
                  "until a pad without a seat presses a button",
                  Parked->Index)));
  PromptParkedSeats();
}

void InputListener::TakeSeat(const SeatRoster::Routing& Routed, PadId Pad) {
  Seat* Taken = Routed.Target;
  InputDevice* Device = Taken->Device.get();
  Device->Controller = PadFor(Pad);
  // player 1 is the keyboard, so the first pad's LED shows player 2
  ShowPlayerOnPad(Device->Controller, Taken->Index);

  if (Routed.What == SeatRoster::Change::Joined) {
    InputErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::SDL_HANDLER_NEW_REG,
        fmt::format("pad {} joined as seat {}", Pad, Taken->Index)));
    return;
  }

  InputErrorReporter.Report(ErrorDetail::CreateError(
      ErrorCode::SDL_HANDLER_ID_SUCCESS,
      fmt::format("pad {} took back parked seat {}", Pad, Taken->Index)));
  if (Taken->Inbox != nullptr) {
    Taken->Inbox->Enqueue(ReconnectControllerSuccessEvent());
  }
  // everyone still waiting has moved up the queue
  PromptParkedSeats();
}

bool InputListener::LobbyPress(const SDL_Event& Event, PadId Pad) {
  const Uint8 Button = Event.gbutton.button;
  if (Roster.SeatOf(Pad) == nullptr) {
    // only A takes a seat
    return Button != SDL_GAMEPAD_BUTTON_SOUTH;
  }
  if (Button != SDL_GAMEPAD_BUTTON_EAST || !Roster.Leave(Pad)) {
    return false;
  }
  ShowPlayerOnPad(PadFor(Pad), -1);
  ShowSeatsOnPads();
  InputErrorReporter.Report(ErrorDetail::CreateError(
      ErrorCode::SDL_HANDLER_NEW_REG,
      fmt::format("pad {} left its seat", Pad)));
  return true;
}

void InputListener::ShowSeatsOnPads() {
  for (const auto& Held : Roster.Seats()) {
    ShowPlayerOnPad(Held->Device->Controller, Held->Index);
  }
}

void InputListener::ShutSeats() {
  for (const auto& Held : Roster.Seats()) {
    if (Held->Index > 0) {
      ShowPlayerOnPad(Held->Device->Controller, -1);
    }
  }
  Roster.ShutSeats();
}

SDL_Gamepad* InputListener::PadFor(PadId Pad) {
  if (Pad <= 0) {
    return nullptr;  // the keyboard, or no id SDL hands out
  }
  return SDL_GetGamepadFromID(static_cast<SDL_JoystickID>(Pad));
}

std::string InputListener::PadSerial(PadId Pad) {
  SDL_Gamepad* Gamepad = PadFor(Pad);
  const char* Serial =
      Gamepad != nullptr ? SDL_GetGamepadSerial(Gamepad) : nullptr;
  return Serial != nullptr ? std::string(Serial) : std::string();
}

void InputListener::ShowPlayerOnPad(SDL_Gamepad* Gamepad, int PlayerIndex) {
  if (Gamepad != nullptr) {
    SDL_SetGamepadPlayerIndex(Gamepad, PlayerIndex);
  }
}

void InputListener::PromptParkedSeats() {
  int Position = 1;
  for (Seat* Waiting : Roster.Parked()) {
    if (Waiting->Inbox != nullptr) {
      Waiting->Inbox->Enqueue(ReconnectControllerPromptEvent(Position));
    }
    ++Position;
  }
}

bool InputListener::IsTriggerAxis(Uint8 Axis) {
  return Axis == SDL_GAMEPAD_AXIS_LEFT_TRIGGER ||
         Axis == SDL_GAMEPAD_AXIS_RIGHT_TRIGGER;
}

float InputListener::NormalizeTrigger(Sint16 RawValue) {
  return std::clamp(
      static_cast<float>(RawValue) / static_cast<float>(SDL_JOYSTICK_AXIS_MAX),
      0.0f, 1.0f);
}

void InputListener::DeviceSetup() {
  int Count = 0;
  SDL_JoystickID* Pads = SDL_GetGamepads(&Count);
  if (Count < 1) {
    InputErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::SDL_NO_CONNECTED_CONTROLLERS));
  }
  // SDL also sends SDL_EVENT_GAMEPAD_ADDED for these; OpenPad ignores a pad
  // that is already open
  for (int i = 0; i < Count; i++) {
    OpenPad(Pads[i]);
  }
  SDL_free(Pads);
}

void InputListener::OpenPad(SDL_JoystickID Id) {
  if (SDL_GetGamepadFromID(Id) != nullptr) {
    // already open, dont stack another reference
    return;
  }
  if (SDL_OpenGamepad(Id) == nullptr) {
    InputErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::SDL_CONTROLLER_FAILED_INIT,
        fmt::format("pad {} failed to open: {}", Id, SDL_GetError())));
  }
}
