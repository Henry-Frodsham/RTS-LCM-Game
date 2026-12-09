// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <SDL2/SDL.h>

#include <string>
#include <vector>

#include "ErrorReporter.h"
#include "EventQueue.h"
#include "InputDevice.h"
#include "InputEvent.h"
#include "SeatRoster.h"

// reads SDL's input events and hands each one to the inbox of the seat it
// belongs to (SeatRoster decides which). main thread only: Application::Loop
// polls it there, and the instance overseer takes its new seats on the same
// thread
class InputListener {
 public:
  explicit InputListener(SDL_Window* Window);

  // hands every event SDL has to HandleEvent
  void Update();

  // routes one SDL event: to a seat's inbox, into claiming a seat, or into
  // parking one. Update calls it for each event it polls; tests call it with
  // events they build, since SDL2 won't let a made up pad's removal through
  // SDL_PushEvent
  void HandleEvent(const SDL_Event& Event);

  // seats made since the last call (the keyboard and mouse's included, the
  // first time), for the overseer to build an instance for each. it then
  // sets each seat's Inbox
  std::vector<Seat*> TakeNewSeats() { return Roster.TakeNewSeats(); }

  const SeatRoster& GetRoster() const { return Roster; }

  ErrorReporter InputErrorReporter;

 private:
  SeatRoster Roster;

  // open every pad already plugged in, so SDL reports its events
  void DeviceSetup();
  void OpenPad(int DeviceIndex);

  // a pad was plugged in or out (SDL_JOYDEVICEADDED / _REMOVED)
  void OnPadAdded(int DeviceIndex);
  void OnPadRemoved(PadId Pad);

  // a pad pressed its way into a seat, new or parked: point the seat's device
  // at the pad and read its bindings. a reclaimed seat's player is told
  void TakeSeat(const SeatRoster::Routing& Routed, PadId Pad);

  // the serial a pad reports, or empty. SDL only has one for some pads,
  // usually PlayStation and Switch Pro ones
  static std::string PadSerial(PadId Pad);

  // lights the pad's player LED, on pads that have one: the seat's player,
  // or none (-1) for a pad without a seat
  static void ShowPlayerOnPad(SDL_Joystick* Joystick, int PlayerIndex);

  // tells every parked seat's player where they are in the queue
  void PromptParkedSeats();

  // event routing, split out of Update so the poll loop stays readable
  // returns false for event types this class doesnt route to a seat
  static bool RouteEvent(const SDL_Event& Event, PadId* OutPad,
                         bool* OutIsPress);
  bool EventBelongsToWindow(const SDL_Event& Event) const;
  void PublishEvent(const SDL_Event& Event, const InputDevice* Device,
                    EventQueue* QueueToNotify);

  // reads the SDL_GameController mapping for a pad and caches the *actual* raw
  // joystick indices onto the device
  void ResolveBindings(InputDevice* Device, PadId InstanceId);

  // helpers
  static bool IsTriggerAxis(const InputDevice* Device, Uint8 Axis);
  static float NormalizeTrigger(Sint16 RawValue);

  // non owning pointer, Ogre owns this since i bound to the main render window
  SDL_Window* SdlWindow;
  Uint32 SdlWindowId = 0;
};
