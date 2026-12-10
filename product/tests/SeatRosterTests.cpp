// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <vector>

#include "input/SeatRoster.h"

// who sits where: the keyboard and mouse from the start, pads by pressing a
// button, and a parked seat waiting for the next free pad to press one. the
// roster calls no SDL, so these drive it with made up pad ids

namespace {
constexpr PadId kPadA = 10;
constexpr PadId kPadB = 11;
constexpr PadId kPadC = 12;
}  // namespace

TEST_CASE("SeatRoster - the keyboard and mouse hold seat 0 from the start") {
  SeatRoster Roster;

  const std::vector<Seat*> New = Roster.TakeNewSeats();
  REQUIRE(New.size() == 1);
  CHECK_EQ(New[0]->Index, 0);
  CHECK(New[0]->Device->InputType == InputDeviceType::KBM);
  CHECK(New[0]->Pad == kKeyboardPad);
  CHECK_FALSE(New[0]->IsParked());

  // any keyboard or mouse event is the seat's, press or not
  const SeatRoster::Routing Routed = Roster.Route(kKeyboardPad, false);
  CHECK(Routed.Target == New[0]);
  CHECK(Routed.What == SeatRoster::Change::None);
  CHECK(Roster.TakeNewSeats().empty());
}

TEST_CASE("SeatRoster - a pad without a seat joins nothing until it presses "
         "a button") {
  SeatRoster Roster;
  Roster.TakeNewSeats();

  // its sticks drifting, or a button coming up, belong to nobody
  CHECK(Roster.Route(kPadA, false).Target == nullptr);
  CHECK(Roster.TakeNewSeats().empty());
  CHECK_EQ(Roster.Seats().size(), 1);

  const SeatRoster::Routing Joined = Roster.Route(kPadA, true);
  REQUIRE(Joined.Target != nullptr);
  CHECK(Joined.What == SeatRoster::Change::Joined);
  CHECK_EQ(Joined.Target->Index, 1);
  CHECK(Joined.Target->Device->InputType == InputDeviceType::CONTROLLER);
  CHECK(Joined.Target->Pad == kPadA);

  // after that, everything from the pad is the seat's
  const SeatRoster::Routing Next = Roster.Route(kPadA, false);
  CHECK(Next.Target == Joined.Target);
  CHECK(Next.What == SeatRoster::Change::None);
  CHECK(Roster.SeatOf(kPadA) == Joined.Target);

  const std::vector<Seat*> New = Roster.TakeNewSeats();
  REQUIRE(New.size() == 1);
  CHECK(New[0] == Joined.Target);
  CHECK(Roster.TakeNewSeats().empty());
}

TEST_CASE("SeatRoster - an unplugged pad parks its seat, and the next free "
         "pad to press a button takes it back, device and all") {
  SeatRoster Roster;
  Seat* Held = Roster.Route(kPadA, true).Target;
  InputDevice* Device = Held->Device.get();
  Roster.TakeNewSeats();

  CHECK(Roster.Unplug(kPadA) == Held);
  CHECK(Held->IsParked());
  CHECK(Roster.SeatOf(kPadA) == nullptr);
  REQUIRE(Roster.Parked().size() == 1);
  CHECK(Roster.Parked().front() == Held);

  // a different pad: nobody's until it presses
  CHECK(Roster.Route(kPadB, false).Target == nullptr);
  const SeatRoster::Routing Back = Roster.Route(kPadB, true);
  CHECK(Back.Target == Held);
  CHECK(Back.What == SeatRoster::Change::Reclaimed);
  CHECK(Held->Pad == kPadB);
  CHECK(Held->Device.get() == Device);  // what everything else keys on
  CHECK(Roster.Parked().empty());

  // no seat was made: the player is the same one
  CHECK(Roster.TakeNewSeats().empty());
  CHECK_EQ(Roster.Seats().size(), 2);
}

TEST_CASE("SeatRoster - a free pad takes a parked seat rather than joining, "
         "longest parked first") {
  SeatRoster Roster;
  Seat* First = Roster.Route(kPadA, true).Target;
  Seat* Second = Roster.Route(kPadB, true).Target;
  Roster.TakeNewSeats();

  Roster.Unplug(kPadB);
  Roster.Unplug(kPadA);

  CHECK(Roster.Route(kPadC, true).Target == Second);
  // and the pad unplugged first can come back for the other
  CHECK(Roster.Route(kPadB, true).Target == First);
  CHECK(Roster.TakeNewSeats().empty());

  // with nobody parked, a free pad joins a new seat again
  Roster.Unplug(kPadC);
  Roster.Route(kPadC, true);  // takes Second back
  const SeatRoster::Routing Joined = Roster.Route(kPadA, true);
  CHECK(Joined.What == SeatRoster::Change::Joined);
  CHECK_EQ(Joined.Target->Index, 3);
}

TEST_CASE("SeatRoster - unplugging a pad without a seat, or the keyboard, "
         "parks nothing") {
  SeatRoster Roster;
  CHECK(Roster.Unplug(kPadA) == nullptr);
  CHECK(Roster.Unplug(kKeyboardPad) == nullptr);
  CHECK(Roster.Parked().empty());
  CHECK(Roster.Route(kKeyboardPad, false).Target != nullptr);
}

TEST_CASE("SeatRoster - a pad that reports a serial goes back to the parked "
         "seat it last drove, ahead of the one parked longest") {
  SeatRoster Roster;
  Seat* First = Roster.Route(kPadA, true, "serial-a").Target;
  Seat* Second = Roster.Route(kPadB, true, "serial-b").Target;
  CHECK_EQ(First->Serial, "serial-a");
  Roster.Unplug(kPadA);
  Roster.Unplug(kPadB);

  // pad B comes back with a new id, and finds its own seat
  const SeatRoster::Routing Back = Roster.Route(kPadC, true, "serial-b");
  CHECK(Back.Target == Second);
  CHECK(Back.What == SeatRoster::Change::Reclaimed);
  REQUIRE(Roster.Parked().size() == 1);
  CHECK(Roster.Parked().front() == First);
}

TEST_CASE("SeatRoster - a pad whose serial matches no parked seat, or that "
         "reports none, is offered the one parked longest") {
  SeatRoster Roster;
  Seat* First = Roster.Route(kPadA, true, "serial-a").Target;
  Seat* Second = Roster.Route(kPadB, true).Target;
  Roster.Unplug(kPadA);
  Roster.Unplug(kPadB);

  CHECK(Roster.Route(kPadC, true, "someone-else").Target == First);
  CHECK_EQ(First->Serial, "someone-else");  // it's that pad's seat now
  CHECK(Roster.Route(kPadA, true).Target == Second);

  // and an empty serial never matches a seat whose pad reported none
  Roster.Unplug(kPadC);
  Roster.Unplug(kPadA);
  CHECK(Roster.Route(kPadB, true).Target == First);
}

TEST_CASE("SeatRoster - a machine has kSeatsPerPeer seats at most") {
  SeatRoster Full;
  const size_t Most = kSeatsPerPeer;
  for (PadId Next = 100; Full.Seats().size() < Most; ++Next) {
    REQUIRE(Full.Route(Next, true).Target != nullptr);
  }
  CHECK_EQ(Full.Seats().back()->Index, kSeatsPerPeer - 1);
  const SeatRoster::Routing Refused = Full.Route(999, true);
  CHECK(Refused.Target == nullptr);
  CHECK(Refused.What == SeatRoster::Change::None);
}

TEST_CASE("SeatRoster - once closed for the game, no pad joins, but a "
          "parked seat is still taken back") {
  SeatRoster Roster;
  REQUIRE(Roster.Route(kPadA, true).Target != nullptr);
  Roster.TakeNewSeats();
  CHECK_FALSE(Roster.IsClosed());

  CHECK_EQ(Roster.Close(), 2);
  CHECK(Roster.IsClosed());
  CHECK_EQ(Roster.Close(), 2);  // closing again changes nothing

  const SeatRoster::Routing Refused = Roster.Route(kPadB, true);
  CHECK(Refused.Target == nullptr);
  CHECK(Refused.What == SeatRoster::Change::None);
  CHECK(Roster.TakeNewSeats().empty());

  // the player whose pad came out keeps their seat
  Seat* Parked = Roster.Unplug(kPadA);
  REQUIRE(Parked != nullptr);
  const SeatRoster::Routing Back = Roster.Route(kPadB, true);
  CHECK(Back.Target == Parked);
  CHECK(Back.What == SeatRoster::Change::Reclaimed);
  CHECK_EQ(Roster.Seats().size(), 2);
}
