// Copyright (c) 2026 Henry Frodsham
#include "SeatRoster.h"

#include <algorithm>
#include <memory>
#include <utility>
#include <vector>

SeatRoster::SeatRoster() { AddSeat(kKeyboardPad, InputDeviceType::KBM); }

SeatRoster::Routing SeatRoster::Route(PadId Pad, bool IsPress) {
  if (Seat* Held = SeatOf(Pad)) {
    return {Held, Change::None};
  }
  if (!IsPress) {
    return {};  // a pad nobody has claimed
  }

  if (!ParkedSeats.empty()) {
    Seat* Reclaimed = ParkedSeats.front();
    ParkedSeats.pop_front();
    Reclaimed->Pad = Pad;
    SeatsByPad[Pad] = Reclaimed;
    return {Reclaimed, Change::Reclaimed};
  }

  return {AddSeat(Pad, InputDeviceType::CONTROLLER), Change::Joined};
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
  SeatsByPad.erase(Found);
  Parking->Pad.reset();
  ParkedSeats.push_back(Parking);
  return Parking;
}

Seat* SeatRoster::SeatOf(PadId Pad) const {
  const auto Found = SeatsByPad.find(Pad);
  return Found == SeatsByPad.end() ? nullptr : Found->second;
}

std::vector<Seat*> SeatRoster::TakeNewSeats() {
  std::vector<Seat*> Taken;
  Taken.swap(NewSeats);
  return Taken;
}

Seat* SeatRoster::AddSeat(PadId Pad, InputDeviceType Type) {
  auto Made = std::make_unique<Seat>();
  Made->Index = static_cast<int>(AllSeats.size());
  Made->PlayerId = Made->Index + 1;
  Made->Device = std::make_unique<InputDevice>(nullptr, Type);
  Made->Pad = Pad;

  Seat* Added = Made.get();
  AllSeats.push_back(std::move(Made));
  SeatsByPad[Pad] = Added;
  NewSeats.push_back(Added);
  return Added;
}
