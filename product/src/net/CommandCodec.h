// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "net/Lockstep.h"
#include "sim/SimCommand.h"

// the simulation's commands as bytes, for the wire and for replays. every
// value is written little endian and every float as its bits, so a command
// decodes to exactly what was encoded on any machine of the same float
// format. no renderer, input or platform types: a command is only ids,
// simulation math and strings
namespace CommandCodec {

// appends Command, stamped with its tick, player and sequence
void Encode(const QueuedCommand& Command, std::vector<uint8_t>* Out);

// reads one command from Bytes starting at *Offset, and moves *Offset past
// it. nothing, with *Offset unchanged, for bytes that end early or name a
// command that doesn't exist
std::optional<QueuedCommand> Decode(const std::vector<uint8_t>& Bytes,
                                    size_t* Offset);

// the same for a whole tick's bundle (Lockstep.h): its tick, peer and hash,
// then its commands
void EncodeBundle(const TickBundle& Bundle, std::vector<uint8_t>* Out);
std::optional<TickBundle> DecodeBundle(const std::vector<uint8_t>& Bytes,
                                       size_t* Offset);

// and for a match's terms
void EncodeMatch(const MatchSettings& Match, std::vector<uint8_t>* Out);
std::optional<MatchSettings> DecodeMatch(const std::vector<uint8_t>& Bytes,
                                         size_t* Offset);

}  // namespace CommandCodec
