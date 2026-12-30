// Copyright (c) 2026 Henry Frodsham
#include "net/MatchCodec.h"

#include <optional>
#include <vector>

#include "input/PlayerNumbering.h"
#include "net/ByteStream.h"

namespace MatchCodec {

void EncodeBundle(const TickBundle& Bundle, std::vector<uint8_t>* Out) {
  ByteWriter W(Out);
  W.Bits(Bundle.Tick);
  W.Bits<int32_t>(Bundle.Peer);
  W.Bits<uint8_t>(Bundle.HasHash);
  W.Bits(Bundle.HashedTick);
  W.Bits(Bundle.Hash);
  W.Bytes(Bundle.Commands);
}

std::optional<TickBundle> DecodeBundle(const std::vector<uint8_t>& Bytes,
                                       size_t* Offset) {
  ByteReader R(Bytes, *Offset);
  TickBundle Bundle;
  Bundle.Tick = R.Bits<uint64_t>();
  Bundle.Peer = R.Bits<int32_t>();
  Bundle.HasHash = R.Bits<uint8_t>() != 0;
  Bundle.HashedTick = R.Bits<uint64_t>();
  Bundle.Hash = R.Bits<uint64_t>();
  Bundle.Commands = R.Bytes();
  if (!R.Ok()) return std::nullopt;
  *Offset = R.Offset();
  return Bundle;
}

void EncodeMatch(const MatchSettings& Match, std::vector<uint8_t>* Out) {
  ByteWriter W(Out);
  W.Bits<int32_t>(Match.LocalPeer);
  W.Bits<int32_t>(Match.Peers);
  W.Bits<int32_t>(Match.FirstPlayerId);
  W.Bits(Match.Seed);
  W.Bits(Match.Subdivisions);
  W.Bits(Match.Radius);
  W.Bits(Match.InputDelay);
}

std::optional<MatchSettings> DecodeMatch(const std::vector<uint8_t>& Bytes,
                                         size_t* Offset) {
  ByteReader R(Bytes, *Offset);
  MatchSettings Match;
  Match.LocalPeer = R.Bits<int32_t>();
  Match.Peers = R.Bits<int32_t>();
  Match.FirstPlayerId = R.Bits<int32_t>();
  Match.Seed = R.Bits<uint32_t>();
  Match.Subdivisions = R.Bits<uint32_t>();
  Match.Radius = R.Bits<float>();
  Match.InputDelay = R.Bits<uint64_t>();
  // a peer outside the match can't be this machine, and player ids start at 1
  if (!R.Ok() || Match.LocalPeer < 0 || Match.LocalPeer >= Match.Peers ||
      Match.FirstPlayerId < kOfflineFirstPlayerId) {
    return std::nullopt;
  }
  *Offset = R.Offset();
  return Match;
}

}  // namespace MatchCodec
