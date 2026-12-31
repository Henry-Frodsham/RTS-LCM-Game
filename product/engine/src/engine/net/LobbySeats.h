// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>
#include <vector>

#include "engine/input/SeatRoster.h"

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

// a seat's line in the lobby. a machine's first seat, its keyboard and
// mouse, is its root; the machine's other seats are split screen, and branch
// off it: "- " leads their text, and the lobby draws them further right
struct LobbySeatLine {
  std::string Text;
  bool Branch = false;
  bool operator==(const LobbySeatLine& Other) const {
    return Text == Other.Text && Branch == Other.Branch;
  }
};

// one line per seat, numbered as their player ids will be (PlayerNumbering.h)
// once Seats is in machine order: "Player 2: controller". online, each line
// also names the machine the seat is at
std::vector<LobbySeatLine> LobbySeatLines(const std::vector<LobbySeat>& Seats,
                                          bool Online);
