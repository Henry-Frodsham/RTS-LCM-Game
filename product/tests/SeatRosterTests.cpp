// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <vector>

#include "engine/input/SeatRoster.h"

// who sits where: the keyboard and mouse from the start, pads by pressing a
// button, and a parked seat waiting for the next free pad to press one. the
// roster calls no SDL, so these drive it with made up pad ids

namespace {
constexpr PadId kPadA = 10;
constexpr PadId kPadB = 11;
constexpr PadId kPadC = 12;

// the lobby opened, Pads pressed their way in, in order, and the game started
// with every seat handed to the overseer
void SeatForGame(SeatRoster* Roster, const std::vector<PadId>& Pads) {
  Roster->OpenSeats();
  for (PadId Pad : Pads) {
    REQUIRE(Roster->Route(Pad, true).Target != nullptr);
  }
  Roster->Close();
  Roster->TakeNewSeats();
}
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
  Roster.OpenSeats();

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
}

TEST_CASE("SeatRoster - an unplugged pad parks its seat, and the next free "
         "pad to press a button takes it back, device and all") {
  SeatRoster Roster;
  SeatForGame(&Roster, {kPadA});
  Seat* Held = Roster.SeatOf(kPadA);
  InputDevice* Device = Held->Device.get();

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
  SeatForGame(&Roster, {kPadA, kPadB});
  Seat* First = Roster.SeatOf(kPadA);
  Seat* Second = Roster.SeatOf(kPadB);

  Roster.Unplug(kPadB);
  Roster.Unplug(kPadA);

  CHECK(Roster.Route(kPadC, true).Target == Second);
  // and the pad unplugged first can come back for the other
  CHECK(Roster.Route(kPadB, true).Target == First);
  CHECK(Roster.TakeNewSeats().empty());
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
  Roster.OpenSeats();
  Seat* First = Roster.Route(kPadA, true, "serial-a").Target;
  Seat* Second = Roster.Route(kPadB, true, "serial-b").Target;
  Roster.Close();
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
  Roster.OpenSeats();
  Seat* First = Roster.Route(kPadA, true, "serial-a").Target;
  Seat* Second = Roster.Route(kPadB, true).Target;
  Roster.Close();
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
  Full.OpenSeats();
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
  Roster.OpenSeats();
  REQUIRE(Roster.Route(kPadA, true).Target != nullptr);
  CHECK_FALSE(Roster.IsClosed());

  CHECK_EQ(Roster.Close(), 2);
  CHECK(Roster.IsClosed());
  CHECK_FALSE(Roster.IsOpen());
  CHECK_EQ(Roster.Close(), 2);  // closing again changes nothing

  const SeatRoster::Routing Refused = Roster.Route(kPadB, true);
  CHECK(Refused.Target == nullptr);
  CHECK(Refused.What == SeatRoster::Change::None);
  // opening it again does nothing now
  Roster.OpenSeats();
  CHECK(Roster.Route(kPadB, true).Target == nullptr);

  // the player whose pad came out keeps their seat
  Seat* Parked = Roster.Unplug(kPadA);
  REQUIRE(Parked != nullptr);
  const SeatRoster::Routing Back = Roster.Route(kPadB, true);
  CHECK(Back.Target == Parked);
  CHECK(Back.What == SeatRoster::Change::Reclaimed);
  CHECK_EQ(Roster.Seats().size(), 2);
}

TEST_CASE("SeatRoster - pads join only while the lobby is open, and leaving "
          "the lobby takes every pad's seat") {
  SeatRoster Roster;
  CHECK_FALSE(Roster.IsOpen());
  CHECK(Roster.Route(kPadA, true).Target == nullptr);

  Roster.OpenSeats();
  REQUIRE(Roster.Route(kPadA, true).Target != nullptr);
  REQUIRE(Roster.Route(kPadB, true).Target != nullptr);
  CHECK_EQ(Roster.Seats().size(), 3);

  Roster.ShutSeats();
  CHECK_FALSE(Roster.IsOpen());
  REQUIRE(Roster.Seats().size() == 1);
  CHECK(Roster.Seats()[0]->Pad == kKeyboardPad);
  CHECK(Roster.SeatOf(kPadA) == nullptr);
  CHECK(Roster.Route(kPadA, true).Target == nullptr);

  // the next lobby starts numbering after the keyboard and mouse again
  Roster.OpenSeats();
  const SeatRoster::Routing Again = Roster.Route(kPadB, true);
  REQUIRE(Again.Target != nullptr);
  CHECK_EQ(Again.Target->Index, 1);
}

TEST_CASE("SeatRoster - in the lobby a pad leaves its seat, and the seats "
          "after it move up") {
  SeatRoster Roster;
  Roster.OpenSeats();
  Seat* First = Roster.Route(kPadA, true).Target;
  Roster.Route(kPadB, true);
  Seat* Third = Roster.Route(kPadC, true).Target;
  REQUIRE(Third != nullptr);
  CHECK_EQ(Third->Index, 3);

  CHECK(Roster.Leave(kPadB));
  CHECK(Roster.SeatOf(kPadB) == nullptr);
  CHECK_EQ(First->Index, 1);
  CHECK_EQ(Third->Index, 2);
  CHECK_EQ(Roster.Seats().size(), 3);

  // it may sit down again, at the end
  CHECK_EQ(Roster.Route(kPadB, true).Target->Index, 3);

  // nobody leaves who has no seat, nor the keyboard and mouse
  CHECK_FALSE(Roster.Leave(999));
  CHECK_FALSE(Roster.Leave(kKeyboardPad));

  // and once the game starts nobody leaves
  Roster.Close();
  CHECK_FALSE(Roster.Leave(kPadA));
  CHECK_EQ(Roster.Seats().size(), 4);
}

TEST_CASE("SeatRoster - a pad unplugged in the lobby gives up its seat "
          "rather than parking it") {
  SeatRoster Roster;
  Roster.OpenSeats();
  Roster.Route(kPadA, true);
  Seat* Second = Roster.Route(kPadB, true).Target;

  CHECK(Roster.Unplug(kPadA) == nullptr);
  CHECK(Roster.Parked().empty());
  CHECK_EQ(Roster.Seats().size(), 2);
  CHECK_EQ(Second->Index, 1);
}

TEST_CASE("SeatRoster - a pad's seat reaches the overseer only once the game "
          "starts, and one that left never does") {
  SeatRoster Roster;
  REQUIRE(Roster.TakeNewSeats().size() == 1);  // the keyboard and mouse

  Roster.OpenSeats();
  Roster.Route(kPadA, true);
  Seat* Stays = Roster.Route(kPadB, true).Target;
  CHECK(Roster.TakeNewSeats().empty());
  CHECK(Roster.Leave(kPadA));

  Roster.Close();
  const std::vector<Seat*> New = Roster.TakeNewSeats();
  CHECK(New == std::vector<Seat*>{Stays});
  CHECK(Roster.TakeNewSeats().empty());
}
