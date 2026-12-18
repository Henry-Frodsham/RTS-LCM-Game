// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "net/NetOptions.h"

TEST_CASE("ParseNetOptions - no options is offline") {
  const auto Options = ParseNetOptions({});
  REQUIRE(Options.has_value());
  CHECK(Options->Mode == NetOptions::Role::Offline);
  CHECK_EQ(Options->Port, kDefaultPort);
}

TEST_CASE("ParseNetOptions - hosting and joining, with and without a port") {
  const auto Host = ParseNetOptions({"--host", "3"});
  REQUIRE(Host.has_value());
  CHECK(Host->Mode == NetOptions::Role::Host);
  CHECK_EQ(Host->Machines, 3);
  CHECK_EQ(Host->Port, kDefaultPort);

  const auto Join = ParseNetOptions({"--port", "9000", "--join", "10.0.0.2"});
  REQUIRE(Join.has_value());
  CHECK(Join->Mode == NetOptions::Role::Join);
  CHECK_EQ(Join->Address, "10.0.0.2");
  CHECK_EQ(Join->Port, 9000);
}

TEST_CASE("ParseNetOptions - a watcher's file and period, alongside any "
          "role") {
  const auto Off = ParseNetOptions({});
  REQUIRE(Off.has_value());
  CHECK_EQ(Off->WatchPath, kDefaultWatchPath);
  CHECK_EQ(Off->WatchEvery, kDefaultWatchEvery);

  const auto Watched = ParseNetOptions(
      {"--watch", "state.json", "--host", "2", "--watch-every", "5"});
  REQUIRE(Watched.has_value());
  CHECK(Watched->Mode == NetOptions::Role::Host);
  CHECK_EQ(Watched->WatchPath, "state.json");
  CHECK_EQ(Watched->WatchEvery, 5);
}

TEST_CASE("ParseNetOptions - a sweep's seed and length") {
  const auto Off = ParseNetOptions({});
  REQUIRE(Off.has_value());
  CHECK_FALSE(Off->FuzzSeed.has_value());
  CHECK_EQ(Off->FuzzSeconds, 0);

  const auto Fuzzed = ParseNetOptions({"--fuzz", "0", "--fuzz-seconds", "90"});
  REQUIRE(Fuzzed.has_value());
  REQUIRE(Fuzzed->FuzzSeed.has_value());
  CHECK_EQ(*Fuzzed->FuzzSeed, 0);
  CHECK_EQ(Fuzzed->FuzzSeconds, 90);
  CHECK(Off->DrivePath.empty());
  const auto Driven = ParseNetOptions({"--drive", "run1"});
  REQUIRE(Driven.has_value());
  CHECK_EQ(Driven->DrivePath, "run1");
  CHECK_FALSE(ParseNetOptions({"--drive"}).has_value());
  CHECK_EQ(Off->MaxFps, 0);
  CHECK_EQ(ParseNetOptions({"--max-fps", "60"})->MaxFps, 60);
  CHECK_FALSE(ParseNetOptions({"--max-fps", "0"}).has_value());
  CHECK_FALSE(ParseNetOptions({"--max-fps", "fast"}).has_value());
  CHECK_FALSE(ParseNetOptions({"--max-fps"}).has_value());
}

TEST_CASE("ParseNetOptions - anything it can't read is refused, and "
          "reported") {
  const std::vector<std::vector<std::string>> Bad = {
      {"--host"},                          // no value
      {"--host", "1"},                     // a match is 2 machines or more
      {"--host", "17"},                    // or 16 at most
      {"--host", "two"},                   // not a number
      {"--host", "2x"},                    // not only a number
      {"--port", "0"},                     // not a port
      {"--port", "65536"},                 // nor this
      {"--host", "2", "--join", "a"},      // both
      {"--join", "a", "--join", "b"},      // twice
      {"--fullscreen"},                    // not an option
      {"--watch"},                         // no file
      {"--watch-every", "0"},              // too often
      {"--watch-every", "72001"},          // too seldom
      {"--fuzz", "-1"},                    // not a seed
      {"--fuzz", "x"},                     // nor this
      {"--fuzz-seconds", "0"},             // no time at all
      {"--fuzz-seconds", "86401"},         // more than a day
  };
  for (const auto& Args : Bad) {
    CAPTURE(Args.size());
    CAPTURE(Args[0]);
    CHECK_FALSE(ParseNetOptions(Args).has_value());
  }
}
