// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cstring>
#include <vector>

#include "net/MatchCodec.h"

TEST_CASE("MatchCodec - a tick's bundle comes back whole, its commands as "
          "they were, and a broken one not at all") {
  TickBundle Sent;
  Sent.Tick = 99;
  Sent.Peer = 3;
  Sent.HasHash = true;
  Sent.HashedTick = 95;
  Sent.Hash = 0x0123456789ABCDEFull;
  Sent.Commands = {0, 255, 7, 7, 128};
  std::vector<uint8_t> Wire;
  MatchCodec::EncodeBundle(Sent, &Wire);

  size_t Offset = 0;
  const auto Got = MatchCodec::DecodeBundle(Wire, &Offset);
  REQUIRE(Got.has_value());
  CHECK_EQ(Offset, Wire.size());
  CHECK_EQ(Got->Tick, 99u);
  CHECK_EQ(Got->Peer, 3);
  CHECK(Got->HasHash);
  CHECK_EQ(Got->HashedTick, 95u);
  CHECK_EQ(Got->Hash, 0x0123456789ABCDEFull);
  CHECK(Got->Commands == Sent.Commands);

  // an empty one is a bundle too
  std::vector<uint8_t> Empty;
  MatchCodec::EncodeBundle(TickBundle{}, &Empty);
  Offset = 0;
  REQUIRE(MatchCodec::DecodeBundle(Empty, &Offset).has_value());
  CHECK_FALSE(MatchCodec::DecodeBundle(Empty, &Offset).has_value());

  // cut anywhere, or claiming more bytes of commands than it carries
  for (size_t Length = 0; Length < Wire.size(); ++Length) {
    const std::vector<uint8_t> Cut(Wire.begin(), Wire.begin() + Length);
    Offset = 0;
    CHECK_FALSE(MatchCodec::DecodeBundle(Cut, &Offset).has_value());
    CHECK_EQ(Offset, 0u);
  }
  std::vector<uint8_t> Lying = Empty;
  const uint32_t Many = 1000;
  std::memcpy(Lying.data() + Lying.size() - sizeof(Many), &Many, sizeof(Many));
  Offset = 0;
  CHECK_FALSE(MatchCodec::DecodeBundle(Lying, &Offset).has_value());
}

TEST_CASE("MatchCodec - a match's terms come back as sent, and a machine "
          "outside the match, or a player id below 1, is refused") {
  MatchSettings Sent;
  Sent.LocalPeer = 2;
  Sent.Peers = 4;
  Sent.FirstPlayerId = 6;
  Sent.Seed = 4242;
  Sent.Subdivisions = 6;
  Sent.Radius = 30.5f;
  Sent.InputDelay = 5;
  std::vector<uint8_t> Wire;
  MatchCodec::EncodeMatch(Sent, &Wire);
  size_t Offset = 0;
  const auto Got = MatchCodec::DecodeMatch(Wire, &Offset);
  REQUIRE(Got.has_value());
  CHECK_EQ(Offset, Wire.size());
  CHECK_EQ(Got->LocalPeer, 2);
  CHECK_EQ(Got->Peers, 4);
  CHECK_EQ(Got->FirstPlayerId, 6);
  CHECK_EQ(Got->Seed, 4242u);
  CHECK_EQ(Got->Subdivisions, 6u);
  CHECK_EQ(Got->Radius, 30.5f);
  CHECK_EQ(Got->InputDelay, 5u);

  for (int Peer : {-1, 4}) {
    MatchSettings Outside = Sent;
    Outside.LocalPeer = Peer;
    std::vector<uint8_t> Bad;
    MatchCodec::EncodeMatch(Outside, &Bad);
    Offset = 0;
    CHECK_FALSE(MatchCodec::DecodeMatch(Bad, &Offset).has_value());
  }
  for (int First : {0, -3}) {
    MatchSettings NoPlayer = Sent;
    NoPlayer.FirstPlayerId = First;
    std::vector<uint8_t> Bad;
    MatchCodec::EncodeMatch(NoPlayer, &Bad);
    Offset = 0;
    CHECK_FALSE(MatchCodec::DecodeMatch(Bad, &Offset).has_value());
  }
  const std::vector<uint8_t> Short(Wire.begin(), Wire.end() - 1);
  Offset = 0;
  CHECK_FALSE(MatchCodec::DecodeMatch(Short, &Offset).has_value());
}
