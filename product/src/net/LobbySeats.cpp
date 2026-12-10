// Copyright (c) 2026 Henry Frodsham
#include "net/LobbySeats.h"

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

std::vector<std::string> LobbySeatLines(const std::vector<LobbySeat>& Seats,
                                        bool Online) {
  std::vector<std::string> Lines;
  for (size_t Index = 0; Index < Seats.size(); ++Index) {
    const LobbySeat& Seat = Seats[Index];
    const char* Device =
        Seat.Controller ? "controller" : "keyboard and mouse";
    if (!Online) {
      Lines.push_back(fmt::format("Player {}: {}", Index + 1, Device));
    } else if (Seat.Machine == 0) {
      Lines.push_back(fmt::format("Player {}: host, {}", Index + 1, Device));
    } else {
      Lines.push_back(fmt::format("Player {}: machine {}, {}", Index + 1,
                                  Seat.Machine + 1, Device));
    }
  }
  return Lines;
}
