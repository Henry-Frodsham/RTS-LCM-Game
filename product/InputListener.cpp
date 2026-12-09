// Copyright (c) 2025 Henry Frodsham
#include "InputListener.h"

#include <string>
#include <vector>

InputListener::InputListener(SDL_Window* Window)
    : InputErrorReporter(), Roster(), SdlWindow(Window) {
  if (SdlWindow != nullptr) {
    SdlWindowId = SDL_GetWindowID(SdlWindow);
  }

  // SDL_INIT_GAMECONTROLLER is what loads the controller mapping database.
  // RenderSystem only inits VIDEO|JOYSTICK, and without the gamecontroller
  // subsystem every SDL_GameControllerGetBindFor* call below fails, which is
  // why the trigger axes were silently never resolving. initialising a
  // subsystem twice is safe so this is defensive rather than a duplicate.
  if (SDL_WasInit(SDL_INIT_GAMECONTROLLER) == 0) {
    if (SDL_InitSubSystem(SDL_INIT_GAMECONTROLLER) != 0) {
      InputErrorReporter.Report(ErrorDetail::CreateError(
          ErrorCode::SDL_CONTROLLER_FAILED_INIT,
          fmt::format("the SDL game controller subsystem failed to init, raw "
                      "button and axis indices cannot be verified and will be "
                      "guessed. SDL reported: {}",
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
  // SDL2 reports pads coming and going as events, including those already
  // plugged in when the joystick subsystem started
  if (Event.type == SDL_JOYDEVICEADDED) {
    OnPadAdded(Event.jdevice.which);
    return;
  }
  if (Event.type == SDL_JOYDEVICEREMOVED) {
    OnPadRemoved(Event.jdevice.which);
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
  PublishEvent(Event, Routed.Target->Device.get(), Routed.Target->Inbox);
}

// decides which pad an SDL event came from, and whether it was a press
// returns false when the event type isnt one this class routes to a seat
bool InputListener::RouteEvent(const SDL_Event& Event, PadId* OutPad,
                               bool* OutIsPress) {
  *OutIsPress = false;
  switch (Event.type) {
    // SDL2 doesnt have any device id for KBM, the roster pins it to seat 0
    case SDL_KEYDOWN:
    case SDL_KEYUP:
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
    case SDL_MOUSEMOTION:
    case SDL_MOUSEWHEEL:
      *OutPad = kKeyboardPad;
      return true;

    // jbutton, not cbutton. SDL_JOYBUTTON* events populate the jbutton member
    // of the union, reading cbutton only worked by accident because the two
    // structs happen to share a layout
    case SDL_JOYBUTTONDOWN:
      *OutPad = Event.jbutton.which;
      *OutIsPress = true;
      return true;
    case SDL_JOYBUTTONUP:
      *OutPad = Event.jbutton.which;
      return true;

    case SDL_JOYAXISMOTION:
      *OutPad = Event.jaxis.which;
      return true;

    default:
      return false;
  }
}

// keyboard and mouse events are window scoped, joystick events arent.
// a windowID of 0 means SDL couldnt attribute the event, so let it through
// rather than dropping input
bool InputListener::EventBelongsToWindow(const SDL_Event& Event) const {
  if (SdlWindowId == 0) {
    return true;
  }

  Uint32 EventWindow = 0;
  switch (Event.type) {
    case SDL_KEYDOWN:
    case SDL_KEYUP:
      EventWindow = Event.key.windowID;
      break;
    case SDL_MOUSEBUTTONDOWN:
    case SDL_MOUSEBUTTONUP:
      EventWindow = Event.button.windowID;
      break;
    case SDL_MOUSEMOTION:
      EventWindow = Event.motion.windowID;
      break;
    case SDL_MOUSEWHEEL:
      EventWindow = Event.wheel.windowID;
      break;
    default:
      return true;
  }

  return EventWindow == 0 || EventWindow == SdlWindowId;
}

void InputListener::PublishEvent(const SDL_Event& Event,
                                 const InputDevice* Device,
                                 EventQueue* QueueToNotify) {
  switch (Event.type) {
    case SDL_KEYDOWN:
      QueueToNotify->Enqueue(RawKBEvent{Event.key, false});
      break;

    case SDL_KEYUP:
      QueueToNotify->Enqueue(RawKBEvent{Event.key, true});
      break;

    case SDL_JOYBUTTONDOWN:
      QueueToNotify->Enqueue(RawButtonEvent{Event.jbutton, false});
      break;

    case SDL_JOYBUTTONUP:
      QueueToNotify->Enqueue(RawButtonEvent{Event.jbutton, true});
      break;

    case SDL_MOUSEMOTION:
      QueueToNotify->Enqueue(RawCursorEvent{Event.motion});
      break;

    case SDL_MOUSEWHEEL:
      QueueToNotify->Enqueue(RawMouseWheelEvent{Event.wheel});
      break;

    case SDL_MOUSEBUTTONDOWN:
      QueueToNotify->Enqueue(RawMouseButtonEvent{Event.button, false});
      break;

    case SDL_MOUSEBUTTONUP:
      QueueToNotify->Enqueue(RawMouseButtonEvent{Event.button, true});
      break;

    // this case covers both joystick and trigger motion, hence both are
    // handled here
    case SDL_JOYAXISMOTION:
      if (IsTriggerAxis(Device, Event.jaxis.axis)) {
        QueueToNotify->Enqueue(
            RawTriggerEvent{Event.jaxis, NormalizeTrigger(Event.jaxis.value)});
      } else {
        QueueToNotify->Enqueue(RawAxisEvent{Event.jaxis});
      }
      break;

    default:
      break;
  }
}

void InputListener::OnPadAdded(int DeviceIndex) {
  OpenPad(DeviceIndex);
  // a pad without a seat shows no player, whatever it showed last time
  ShowPlayerOnPad(
      SDL_JoystickFromInstanceID(SDL_JoystickGetDeviceInstanceID(DeviceIndex)),
      -1);
  InputErrorReporter.Report(ErrorDetail::CreateError(
      ErrorCode::SDL_CONTOLLER_CONNECT,
      fmt::format("a pad was plugged in (device index {}). it joins, or takes "
                  "back a parked seat, when it presses a button",
                  DeviceIndex)));
}

void InputListener::OnPadRemoved(PadId Pad) {
  Seat* Parked = Roster.Unplug(Pad);

  // every reference this listener opened, so the pad's slot in SDL is freed.
  // the parked seat's device stops pointing at it first. bounded, since each
  // close only drops one reference
  if (Parked != nullptr) {
    Parked->Device->Controller = nullptr;
  }
  for (int i = 0; i < 4; ++i) {
    SDL_Joystick* Joystick = SDL_JoystickFromInstanceID(Pad);
    if (Joystick == nullptr) {
      break;
    }
    SDL_JoystickClose(Joystick);
  }

  if (Parked == nullptr) {
    return;  // it never claimed a seat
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
  Device->Controller = SDL_JoystickFromInstanceID(Pad);
  ResolveBindings(Device, Pad);
  // player 1 is the keyboard, so the first pad's LED shows player 2
  ShowPlayerOnPad(Device->Controller, Taken->PlayerId - 1);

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

std::string InputListener::PadSerial(PadId Pad) {
  SDL_Joystick* Joystick = SDL_JoystickFromInstanceID(Pad);
  const char* Serial =
      Joystick != nullptr ? SDL_JoystickGetSerial(Joystick) : nullptr;
  return Serial != nullptr ? std::string(Serial) : std::string();
}

void InputListener::ShowPlayerOnPad(SDL_Joystick* Joystick, int PlayerIndex) {
  if (Joystick != nullptr) {
    SDL_JoystickSetPlayerIndex(Joystick, PlayerIndex);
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

bool InputListener::IsTriggerAxis(const InputDevice* Device, Uint8 Axis) {
  const ControllerBindings& Binds = Device->Bindings;
  const int AxisIndex = static_cast<int>(Axis);

  if (Binds.Resolved) {
    // the pads own mapping is authoritative, no need to guess
    return AxisIndex == Binds.LeftTriggerAxis ||
           AxisIndex == Binds.RightTriggerAxis;
  }

  // no SDL mapping exists for this pad, fall back to the resting position
  // heuristic: triggers rest at the axis minimum, sticks rest centred
  Sint16 InitialState = 0;
  if (Device->Controller != nullptr &&
      SDL_JoystickGetAxisInitialState(Device->Controller, Axis,
                                      &InitialState) == SDL_TRUE) {
    return InitialState == SDL_JOYSTICK_AXIS_MIN;
  }
  return false;
}

float InputListener::NormalizeTrigger(Sint16 RawValue) {
  return (RawValue - SDL_JOYSTICK_AXIS_MIN) /
         static_cast<float>(SDL_JOYSTICK_AXIS_MAX - SDL_JOYSTICK_AXIS_MIN);
}

void InputListener::DeviceSetup() {
  const int NumJoySticks = SDL_NumJoysticks();
  if (NumJoySticks < 1) {
    InputErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::SDL_NO_CONNECTED_CONTROLLERS));
  }
  // SDL also sends SDL_JOYDEVICEADDED for these; OpenPad ignores a pad that
  // is already open
  for (int i = 0; i < NumJoySticks; i++) {
    OpenPad(i);
  }
}

void InputListener::OpenPad(int DeviceIndex) {
  if (SDL_JoystickFromInstanceID(SDL_JoystickGetDeviceInstanceID(
          DeviceIndex)) != nullptr) {
    // already open, dont stack another reference
    return;
  }
  if (SDL_JoystickOpen(DeviceIndex) == nullptr) {
    InputErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::SDL_CONTROLLER_FAILED_INIT,
        fmt::format("controller at device index {} failed to init: {}",
                    DeviceIndex, SDL_GetError())));
  }
}

// asks SDL what the raw joystick indices actually are for this specific pad,
// instead of assuming a layout. bindType tells us whether the control is even
// wired up the way we expect on this device
void InputListener::ResolveBindings(InputDevice* Device, PadId InstanceId) {
  Device->Bindings = ControllerBindings{};

  int DeviceIndex = -1;
  for (int i = 0; i < SDL_NumJoysticks(); i++) {
    if (SDL_JoystickGetDeviceInstanceID(i) == InstanceId) {
      DeviceIndex = i;
      break;
    }
  }

  if (DeviceIndex < 0) {
    InputErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::BAD_SDL_ID_ON_REQUEST,
        fmt::format("no device index maps to instance id {}, its raw button "
                    "and axis indices cant be resolved",
                    InstanceId)));
    return;
  }

  if (SDL_IsGameController(DeviceIndex) == SDL_FALSE) {
    InputErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::SDL_CONTOLLER_CONNECT,
        fmt::format("SDL has no controller mapping for \"{}\", the translator "
                    "will fall back to assumed raw indices",
                    SDL_JoystickNameForIndex(DeviceIndex) != nullptr
                        ? SDL_JoystickNameForIndex(DeviceIndex)
                        : "unknown device")));
    return;
  }

  // hold our own joystick reference across the SDL_GameControllerClose below.
  // closing the controller decrements the joysticks ref count, and if the
  // controller held the only one it would close the joystick out from under
  // Device->Controller
  SDL_JoystickOpen(DeviceIndex);

  SDL_GameController* GameCtrl = SDL_GameControllerOpen(DeviceIndex);
  if (GameCtrl == nullptr) {
    InputErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::SDL_CONTROLLER_FAILED_INIT,
        fmt::format("could not open device index {} as a game controller: {}",
                    DeviceIndex, SDL_GetError())));
    return;
  }

  auto RawAxis = [GameCtrl](SDL_GameControllerAxis Axis) {
    SDL_GameControllerButtonBind Bind =
        SDL_GameControllerGetBindForAxis(GameCtrl, Axis);
    return Bind.bindType == SDL_CONTROLLER_BINDTYPE_AXIS ? Bind.value.axis : -1;
  };

  auto RawButton = [GameCtrl](SDL_GameControllerButton Button) {
    SDL_GameControllerButtonBind Bind =
        SDL_GameControllerGetBindForButton(GameCtrl, Button);
    return Bind.bindType == SDL_CONTROLLER_BINDTYPE_BUTTON ? Bind.value.button
                                                           : -1;
  };

  ControllerBindings& Binds = Device->Bindings;
  Binds.LeftTriggerAxis = RawAxis(SDL_CONTROLLER_AXIS_TRIGGERLEFT);
  Binds.RightTriggerAxis = RawAxis(SDL_CONTROLLER_AXIS_TRIGGERRIGHT);
  Binds.LeftStickXAxis = RawAxis(SDL_CONTROLLER_AXIS_LEFTX);
  Binds.LeftStickYAxis = RawAxis(SDL_CONTROLLER_AXIS_LEFTY);
  Binds.RightStickXAxis = RawAxis(SDL_CONTROLLER_AXIS_RIGHTX);
  Binds.RightStickYAxis = RawAxis(SDL_CONTROLLER_AXIS_RIGHTY);

  Binds.FaceButtonA = RawButton(SDL_CONTROLLER_BUTTON_A);
  Binds.FaceButtonB = RawButton(SDL_CONTROLLER_BUTTON_B);
  Binds.FaceButtonX = RawButton(SDL_CONTROLLER_BUTTON_X);
  Binds.FaceButtonY = RawButton(SDL_CONTROLLER_BUTTON_Y);
  Binds.LeftShoulder = RawButton(SDL_CONTROLLER_BUTTON_LEFTSHOULDER);
  Binds.RightShoulder = RawButton(SDL_CONTROLLER_BUTTON_RIGHTSHOULDER);
  Binds.Start = RawButton(SDL_CONTROLLER_BUTTON_START);

  Binds.Resolved = true;

  SDL_GameControllerClose(GameCtrl);

  InputErrorReporter.Report(ErrorDetail::CreateError(
      ErrorCode::SDL_CONTOLLER_CONNECT,
      fmt::format("resolved raw indices for instance {} - A:{} B:{} X:{} Y:{} "
                  "LT axis:{} RT axis:{} LX axis:{} LY axis:{}",
                  InstanceId, Binds.FaceButtonA, Binds.FaceButtonB,
                  Binds.FaceButtonX, Binds.FaceButtonY, Binds.LeftTriggerAxis,
                  Binds.RightTriggerAxis, Binds.LeftStickXAxis,
                  Binds.LeftStickYAxis)));
}
