// Copyright (c) 2026 Henry Frodsham
#include "engine/net/LobbySeats.h"

#include <fmt/format.h>

#include <string>
#include <vector>

std::vector<LobbySeat> LobbySeatsOf(const SeatRoster& Roster, int Machine) {
  std::vector<LobbySeat> Seats;
  for (const auto& Held : Roster.Seats()) {
    Seats.push_back(LobbySeat{
        Machine, Held->Device->InputType == InputDeviceType::CONTROLLER});
  }
  return Seats;
}

std::vector<LobbySeatLine> LobbySeatLines(const std::vector<LobbySeat>& Seats,
                                          bool Online) {
  std::vector<LobbySeatLine> Lines;
  for (size_t Index = 0; Index < Seats.size(); ++Index) {
    const LobbySeat& Seat = Seats[Index];
    const bool Branch =
        Index > 0 && Seats[Index - 1].Machine == Seat.Machine;
    const char* Device =
        Seat.Controller ? "controller" : "keyboard and mouse";
    std::string Where;
    if (Online) {
      Where = Seat.Machine == 0 ? "host, "
                                : fmt::format("machine {}, ", Seat.Machine + 1);
    }
    Lines.push_back(LobbySeatLine{
        fmt::format("{}Player {}: {}{}", Branch ? "- " : "", Index + 1, Where,
                    Device),
        Branch});
  }
  return Lines;
}
