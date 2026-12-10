// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>
#include <vector>

#include "input/SeatRoster.h"

// one seat as the lobby lists it. online every machine is shown every
// machine's seats, so it says whose it is
struct LobbySeat {
  // 0 for the host, or offline for this machine; then each guest in the order
  // it joined
  int Machine = 0;
  bool Controller = false;
  bool operator==(const LobbySeat& Other) const {
    return Machine == Other.Machine && Controller == Other.Controller;
  }
};

// Roster's seats, in order, as Machine's
std::vector<LobbySeat> LobbySeatsOf(const SeatRoster& Roster, int Machine);

// one line per seat, numbered as their player ids will be (PlayerNumbering.h)
// once Seats is in machine order: "Player 2: controller". online, each line
// also names the machine the seat is at
std::vector<std::string> LobbySeatLines(const std::vector<LobbySeat>& Seats,
                                        bool Online);
