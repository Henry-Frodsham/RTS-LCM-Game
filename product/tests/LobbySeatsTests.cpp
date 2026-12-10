// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "input/SeatRoster.h"
#include "net/LobbySeats.h"

// the lobby's seat list: one line per seat, numbered as the players will be

TEST_CASE("LobbySeats - a roster's seats, in order, each as its machine's") {
  SeatRoster Roster;
  Roster.OpenSeats();
  Roster.Route(40, true);
  const std::vector<LobbySeat> Seats = LobbySeatsOf(Roster, 2);
  CHECK(Seats == std::vector<LobbySeat>{{2, false}, {2, true}});
}

TEST_CASE("LobbySeats - offline, each line is the player and their device") {
  const std::vector<std::string> Lines =
      LobbySeatLines({{0, false}, {0, true}, {0, true}}, false);
  CHECK(Lines == std::vector<std::string>{"Player 1: keyboard and mouse",
                                          "Player 2: controller",
                                          "Player 3: controller"});
}

TEST_CASE("LobbySeats - online, each line names the machine, the host's "
          "first") {
  const std::vector<std::string> Lines =
      LobbySeatLines({{0, false}, {1, false}, {1, true}}, true);
  CHECK(Lines ==
        std::vector<std::string>{"Player 1: host, keyboard and mouse",
                                 "Player 2: machine 2, keyboard and mouse",
                                 "Player 3: machine 2, controller"});
}

TEST_CASE("LobbySeats - no seats is no lines") {
  CHECK(LobbySeatLines({}, false).empty());
  CHECK(LobbySeatLines({}, true).empty());
}
