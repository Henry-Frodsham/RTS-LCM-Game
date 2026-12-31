// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "engine/net/Lockstep.h"

// what a match's machines send each other as bytes (ByteStream.h). a
// bundle's commands are bytes already, and carried unread
namespace MatchCodec {

// appends Bundle
void EncodeBundle(const TickBundle& Bundle, std::vector<uint8_t>* Out);

// reads one from Bytes starting at *Offset, and moves *Offset past it.
// nothing, with *Offset unchanged, for bytes that end early
std::optional<TickBundle> DecodeBundle(const std::vector<uint8_t>& Bytes,
                                       size_t* Offset);

// the same for a match's terms. a machine outside the match, or a player id
// below the first, is refused too
void EncodeMatch(const MatchSettings& Match, std::vector<uint8_t>* Out);
std::optional<MatchSettings> DecodeMatch(const std::vector<uint8_t>& Bytes,
                                         size_t* Offset);

}  // namespace MatchCodec
