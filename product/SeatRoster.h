// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <deque>          // NOLINT(build/include_order)
#include <memory>         // NOLINT(build/include_order)
#include <optional>       // NOLINT(build/include_order)
#include <unordered_map>  // NOLINT(build/include_order)
#include <vector>         // NOLINT(build/include_order)

#include "EventQueue.h"
#include "InputDevice.h"

// the pad an input event came from: SDL's joystick instance id, or
// kKeyboardPad for the keyboard and mouse, which SDL2 gives no id
using PadId = int32_t;
inline constexpr PadId kKeyboardPad = -1;

// a place at this machine for one player: what a player owns, rather than a
// device. a pad joins by claiming a seat, and a seat outlives its pad being
// unplugged (it is parked until a pad claims it back), so a player keeps their
// instance, viewport and units through a reconnect
struct Seat {
  // the local slot: 0 for the keyboard and mouse, then in the order pads
  // joined
  int Index;

  // the match participant this seat plays as. kept apart from Index because
  // online the two differ; for local play it is Index + 1
  int PlayerId;

  // the handle everything per seat keys on (the translator, viewport,
  // overlays, menus). made once with the seat and kept for its life, so a
  // reconnect changes what is behind it - the joystick, its bindings - and
  // not the pointer
  std::unique_ptr<InputDevice> Device;

  // the pad driving the seat, or none while it is parked
  std::optional<PadId> Pad;

  // the instance's inbox, once the overseer has built the seat's instance.
  // input that arrives before then is dropped
  EventQueue* Inbox = nullptr;

  bool IsParked() const { return !Pad.has_value(); }
};

// decides which seat each pad's input belongs to. it calls no SDL: the
// listener tells it which pad an event came from and whether the event was a
// button press, and does the SDL work the answer asks for. main thread only,
// like the listener
//
// the rules, in the console model:
// - the keyboard and mouse hold seat 0 from the start
// - a pad that holds no seat joins by pressing a button. plugging one in, or
//   its sticks drifting, joins nothing
// - a pad that is unplugged parks its seat, and its player is told
// - while any seat is parked, the next pad without a seat to press a button
//   takes the one parked longest, instead of joining a new one
class SeatRoster {
 public:
  SeatRoster();

  enum class Change { None, Joined, Reclaimed };
  struct Routing {
    // nullptr: nobody's input, drop the event
    Seat* Target = nullptr;
    // what this event did to Target. the press that joins or reclaims a seat
    // is spent doing that, and isn't passed on as input
    Change What = Change::None;
  };

  // the seat Pad's event belongs to. IsPress says whether it was a button
  // going down, the only kind of event that claims a seat
  Routing Route(PadId Pad, bool IsPress);

  // Pad has been unplugged. its seat, if it had one, is parked and returned
  Seat* Unplug(PadId Pad);

  // the seat Pad is driving, or nullptr
  Seat* SeatOf(PadId Pad) const;

  // seats made since the last call, oldest first. the overseer builds an
  // instance for each
  std::vector<Seat*> TakeNewSeats();

  // the seats waiting for a pad, longest parked first
  const std::deque<Seat*>& Parked() const { return ParkedSeats; }

  const std::vector<std::unique_ptr<Seat>>& Seats() const { return AllSeats; }

 private:
  Seat* AddSeat(PadId Pad, InputDeviceType Type);

  std::vector<std::unique_ptr<Seat>> AllSeats;
  // looked up, never walked, so hash order never decides anything
  std::unordered_map<PadId, Seat*> SeatsByPad;
  std::deque<Seat*> ParkedSeats;
  std::vector<Seat*> NewSeats;
};
