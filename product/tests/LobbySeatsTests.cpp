// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "engine/input/SeatRoster.h"
#include "engine/net/LobbySeats.h"

// the lobby's seat list: one line per seat, numbered as the players will be

TEST_CASE("LobbySeats - a roster's seats, in order, each as its machine's") {
  SeatRoster Roster;
  Roster.OpenSeats();
  Roster.Route(40, true);
  const std::vector<LobbySeat> Seats = LobbySeatsOf(Roster, 2);
  CHECK(Seats == std::vector<LobbySeat>{{2, false}, {2, true}});
}

namespace {
using Lines = std::vector<LobbySeatLine>;
}  // namespace

TEST_CASE("LobbySeats - offline, each line is the player and their device, "
          "and split screen seats branch off the first") {
  CHECK(LobbySeatLines({{0, false}, {0, true}, {0, true}}, false) ==
        Lines{{"Player 1: keyboard and mouse", false},
              {"- Player 2: controller", true},
              {"- Player 3: controller", true}});
}

TEST_CASE("LobbySeats - online, each line names the machine, the host's "
          "first, and each machine's split screen seats branch off its "
          "own first") {
  CHECK(LobbySeatLines({{0, false}, {0, true}, {1, false}, {1, true},
                        {1, true}, {2, false}},
                       true) ==
        Lines{{"Player 1: host, keyboard and mouse", false},
              {"- Player 2: host, controller", true},
              {"Player 3: machine 2, keyboard and mouse", false},
              {"- Player 4: machine 2, controller", true},
              {"- Player 5: machine 2, controller", true},
              {"Player 6: machine 3, keyboard and mouse", false}});
}

TEST_CASE("LobbySeats - one seat per machine is no branches") {
  CHECK(LobbySeatLines({{0, false}, {1, false}}, true) ==
        Lines{{"Player 1: host, keyboard and mouse", false},
              {"Player 2: machine 2, keyboard and mouse", false}});
  CHECK(LobbySeatLines({{0, true}}, false) ==
        Lines{{"Player 1: controller", false}});
}

TEST_CASE("LobbySeats - no seats is no lines") {
  CHECK(LobbySeatLines({}, false).empty());
  CHECK(LobbySeatLines({}, true).empty());
}
