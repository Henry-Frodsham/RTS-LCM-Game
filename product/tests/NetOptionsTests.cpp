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
  };
  for (const auto& Args : Bad) {
    CAPTURE(Args.size());
    CAPTURE(Args[0]);
    CHECK_FALSE(ParseNetOptions(Args).has_value());
  }
}
