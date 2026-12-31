// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <SDL3/SDL.h>

#include <string>
#include <vector>

#include "engine/core/ErrorReporter.h"
#include "engine/core/EventQueue.h"
#include "engine/input/InputDevice.h"
#include "engine/input/InputEvent.h"
#include "engine/input/SeatRoster.h"

// reads SDL's input events and hands each one to the inbox of the seat it
// belongs to (SeatRoster decides which). main thread only: Application::Loop
// polls it there, and the instance overseer takes its new seats on the same
// thread
//
// pads are read through SDL's gamepad API, which names each control the same
// on every pad (SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_AXIS_LEFT_TRIGGER ...)
// from its mapping database, so nothing here deals in a pad's own button or
// axis numbers. a joystick SDL has no mapping for isn't a gamepad, sends no
// gamepad events and can't join
class InputListener {
 public:
  explicit InputListener(SDL_Window* Window);

  // hands every event SDL has to HandleEvent
  void Update();

  // routes one SDL event: to a seat's inbox, into claiming a seat, or into
  // parking one. Update calls it for each event it polls; tests call it with
  // events they build, for pads that don't exist
  void HandleEvent(const SDL_Event& Event);

  // seats made since the last call (the keyboard and mouse's included, the
  // first time), for the overseer to build an instance for each. it then
  // sets each seat's Inbox
  std::vector<Seat*> TakeNewSeats() { return Roster.TakeNewSeats(); }

  const SeatRoster& GetRoster() const { return Roster; }

  // the game is starting: no new seats (SeatRoster::Close). how many there are
  int CloseSeats() { return Roster.Close(); }

  // the lobby opened, or was left without a game (SeatRoster). while it is
  // open a pad joins by pressing A (south) and leaves by pressing B (east)
  void OpenSeats() { Roster.OpenSeats(); }
  void ShutSeats();

  // how far a trigger is pulled, 0 at rest to 1 fully, from the value SDL
  // reports for it (0 to SDL_JOYSTICK_AXIS_MAX)
  static float NormalizeTrigger(Sint16 RawValue);

  ErrorReporter InputErrorReporter;

 private:
  SeatRoster Roster;

  // open every pad already plugged in, so SDL reports its events
  void DeviceSetup();
  void OpenPad(SDL_JoystickID Id);

  // a pad was plugged in or out (SDL_EVENT_GAMEPAD_ADDED / _REMOVED)
  void OnPadAdded(SDL_JoystickID Id);
  void OnPadRemoved(PadId Pad);

  // a pad pressed its way into a seat, new or parked: point the seat's device
  // at the pad. a reclaimed seat's player is told
  void TakeSeat(const SeatRoster::Routing& Routed, PadId Pad);

  // in the lobby, a press is a seat being taken or given up rather than
  // input. true if this one was spent that way, or isn't anybody's
  bool LobbyPress(const SDL_Event& Event, PadId Pad);

  // after a seat leaves the ones behind it are renumbered, so every pad's
  // LED is shown again
  void ShowSeatsOnPads();

  // the open pad behind an id, or null (unplugged, or never opened)
  static SDL_Gamepad* PadFor(PadId Pad);

  // the serial a pad reports, or empty. SDL only has one for some pads,
  // usually PlayStation and Switch Pro ones
  static std::string PadSerial(PadId Pad);

  // lights the pad's player LED, on pads that have one: the seat's player,
  // or none (-1) for a pad without a seat
  static void ShowPlayerOnPad(SDL_Gamepad* Gamepad, int PlayerIndex);

  // tells every parked seat's player where they are in the queue
  void PromptParkedSeats();

  // event routing, split out of Update so the poll loop stays readable
  // returns false for event types this class doesnt route to a seat
  static bool RouteEvent(const SDL_Event& Event, PadId* OutPad,
                         bool* OutIsPress);
  bool EventBelongsToWindow(const SDL_Event& Event) const;
  static void PublishEvent(const SDL_Event& Event, EventQueue* QueueToNotify);

  static bool IsTriggerAxis(Uint8 Axis);

  // non owning pointer, Ogre owns this since i bound to the main render window
  SDL_Window* SdlWindow;
  SDL_WindowID SdlWindowId = 0;
};
