// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <deque>          // NOLINT(build/include_order)
#include <memory>         // NOLINT(build/include_order)
#include <optional>       // NOLINT(build/include_order)
#include <string>         // NOLINT(build/include_order)
#include <unordered_map>  // NOLINT(build/include_order)
#include <vector>         // NOLINT(build/include_order)

#include "engine/core/EventQueue.h"
#include "engine/input/InputDevice.h"
#include "engine/input/PlayerNumbering.h"

// the pad an input event came from: SDL's joystick instance id (an unsigned
// SDL_JoystickID, which counts up from 1, so it fits), or kKeyboardPad for
// the keyboard and mouse, which this game doesn't tell apart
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

  // the handle everything per seat keys on (the translator, viewport,
  // overlays, menus). made once with the seat and kept for its life, so a
  // reconnect changes what is behind it - the pad - and not the pointer
  std::unique_ptr<InputDevice> Device;

  // the pad driving the seat, or none while it is parked
  std::optional<PadId> Pad;

  // the serial the seat's last pad reported, empty if it reported none.
  // pads of the same model share everything else SDL can tell apart, and a
  // pad's id changes when it is plugged back in, so this is the only way to
  // know it is the same pad. most Xbox pads report none
  std::string Serial;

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
// - pads join only while the lobby has seating open (OpenSeats): a pad that
//   holds no seat joins by pressing (the listener says which presses count).
//   plugging one in, or its sticks drifting, joins nothing
// - until the game starts a pad may leave its seat (Leave), and one unplugged
//   leaves it too. the seats after it move up, so they stay numbered in order
// - a pad's seat reaches the overseer, which gives it a viewport, only once
//   the game starts (Close): split screen is the game's, not the menus'
// - in the game, a pad that is unplugged parks its seat, and its player is
//   told
// - while any seat is parked, the next pad without a seat to press a button
//   takes a parked seat instead of joining a new one: the one its serial says
//   it last drove, if it reports one and that seat is parked, otherwise the
//   one parked longest
// - once the game starts (Close), nobody new joins: player ids are given out
//   then, so a parked seat can still be taken back but no seat is added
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
  // going down, the only kind of event that claims a seat. Serial is the
  // pad's, if it reports one; it is only read when the press claims a seat
  Routing Route(PadId Pad, bool IsPress, const std::string& Serial = "");

  // Pad has been unplugged. its seat, if it had one, is parked and returned
  Seat* Unplug(PadId Pad);

  // the seat Pad is driving, or nullptr
  Seat* SeatOf(PadId Pad) const;

  // the lobby is open: pads may join. does nothing once closed
  void OpenSeats();
  // the lobby was left without a game: every pad's seat goes, and no pad
  // joins until it opens again. does nothing once closed
  void ShutSeats();
  bool IsOpen() const { return Open; }

  // Pad gives up its seat, before the game starts. false if it held none, or
  // the game has started
  bool Leave(PadId Pad);

  // seats made since the last call, oldest first: the keyboard and mouse's
  // from the start, a pad's once the game starts. the overseer builds an
  // instance for each
  std::vector<Seat*> TakeNewSeats();

  // the seats waiting for a pad, longest parked first
  const std::deque<Seat*>& Parked() const { return ParkedSeats; }

  const std::vector<std::unique_ptr<Seat>>& Seats() const { return AllSeats; }

  // no new seat from now on. how many seats there are, which is how many
  // player ids this machine needs. closing twice changes nothing
  int Close();
  bool IsClosed() const { return Closed; }

 private:
  Seat* AddSeat(PadId Pad, InputDeviceType Type, const std::string& Serial);

  std::vector<std::unique_ptr<Seat>> AllSeats;
  // looked up, never walked, so hash order never decides anything
  std::unordered_map<PadId, Seat*> SeatsByPad;
  std::deque<Seat*> ParkedSeats;
  std::vector<Seat*> NewSeats;
  bool Open = false;
  bool Closed = false;

  // takes Leaving out, and moves the seats after it up one
  void RemoveSeat(Seat* Leaving);
};
