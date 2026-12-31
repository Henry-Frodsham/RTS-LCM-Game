// Copyright (c) 2026 Henry Frodsham
#include "engine/input/SeatRoster.h"

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

SeatRoster::SeatRoster() { AddSeat(kKeyboardPad, InputDeviceType::KBM, ""); }

SeatRoster::Routing SeatRoster::Route(PadId Pad, bool IsPress,
                                      const std::string& Serial) {
  if (Seat* Held = SeatOf(Pad)) {
    return {Held, Change::None};
  }
  if (!IsPress) {
    return {};  // a pad nobody has claimed
  }

  if (!ParkedSeats.empty()) {
    // a pad that says which it is goes back to its own seat. one that says
    // nothing, or whose seat isn't parked, is offered the longest parked
    auto Chosen = ParkedSeats.begin();
    if (!Serial.empty()) {
      const auto Own = std::find_if(
          ParkedSeats.begin(), ParkedSeats.end(),
          [&Serial](const Seat* Waiting) { return Waiting->Serial == Serial; });
      if (Own != ParkedSeats.end()) {
        Chosen = Own;
      }
    }
    Seat* Reclaimed = *Chosen;
    ParkedSeats.erase(Chosen);
    Reclaimed->Pad = Pad;
    Reclaimed->Serial = Serial;
    SeatsByPad[Pad] = Reclaimed;
    return {Reclaimed, Change::Reclaimed};
  }

  if (!Open || Closed ||
      AllSeats.size() >= static_cast<size_t>(kSeatsPerPeer)) {
    return {};
  }
  return {AddSeat(Pad, InputDeviceType::CONTROLLER, Serial), Change::Joined};
}

Seat* SeatRoster::Unplug(PadId Pad) {
  if (Pad == kKeyboardPad) {
    return nullptr;  // the keyboard and mouse never leave
  }
  const auto Found = SeatsByPad.find(Pad);
  if (Found == SeatsByPad.end()) {
    return nullptr;
  }
  Seat* Parking = Found->second;
  if (!Closed) {
    RemoveSeat(Parking);  // nobody is playing it yet, so it isn't kept
    return nullptr;
  }
  SeatsByPad.erase(Found);
  Parking->Pad.reset();
  ParkedSeats.push_back(Parking);
  return Parking;
}

Seat* SeatRoster::SeatOf(PadId Pad) const {
  const auto Found = SeatsByPad.find(Pad);
  return Found == SeatsByPad.end() ? nullptr : Found->second;
}

void SeatRoster::OpenSeats() {
  if (!Closed) {
    Open = true;
  }
}

void SeatRoster::ShutSeats() {
  if (Closed) {
    return;
  }
  Open = false;
  while (AllSeats.size() > 1) {
    RemoveSeat(AllSeats.back().get());
  }
}

bool SeatRoster::Leave(PadId Pad) {
  Seat* Leaving = Pad == kKeyboardPad ? nullptr : SeatOf(Pad);
  if (Closed || Leaving == nullptr) {
    return false;
  }
  RemoveSeat(Leaving);
  return true;
}

void SeatRoster::RemoveSeat(Seat* Leaving) {
  if (Leaving->Pad) {
    SeatsByPad.erase(*Leaving->Pad);
  }
  NewSeats.erase(std::remove(NewSeats.begin(), NewSeats.end(), Leaving),
                 NewSeats.end());
  AllSeats.erase(AllSeats.begin() + Leaving->Index);
  for (size_t Index = 0; Index < AllSeats.size(); ++Index) {
    AllSeats[Index]->Index = static_cast<int>(Index);
  }
}

int SeatRoster::Close() {
  Closed = true;
  Open = false;
  return static_cast<int>(AllSeats.size());
}

std::vector<Seat*> SeatRoster::TakeNewSeats() {
  // a pad's seat waits for the game, so the keyboard and mouse's is the only
  // one handed over before it
  std::vector<Seat*> Taken;
  std::vector<Seat*> Waiting;
  for (Seat* New : NewSeats) {
    (Closed || New->Index == 0 ? Taken : Waiting).push_back(New);
  }
  NewSeats.swap(Waiting);
  return Taken;
}

Seat* SeatRoster::AddSeat(PadId Pad, InputDeviceType Type,
                          const std::string& Serial) {
  auto Made = std::make_unique<Seat>();
  Made->Index = static_cast<int>(AllSeats.size());
  Made->Device = std::make_unique<InputDevice>(nullptr, Type);
  Made->Pad = Pad;
  Made->Serial = Serial;

  Seat* Added = Made.get();
  AllSeats.push_back(std::move(Made));
  SeatsByPad[Pad] = Added;
  NewSeats.push_back(Added);
  return Added;
}
