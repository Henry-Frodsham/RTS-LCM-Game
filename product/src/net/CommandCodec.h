// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <optional>
#include <vector>

#include "sim/SimCommand.h"

// the simulation's commands as bytes (ByteStream.h), for the wire and for
// replays, so a command decodes to exactly what was encoded. no renderer,
// input or platform types: a command is only ids, simulation math and strings
namespace CommandCodec {

// appends Command, stamped with its tick, player and sequence
void Encode(const QueuedCommand& Command, std::vector<uint8_t>* Out);

// reads one command from Bytes starting at *Offset, and moves *Offset past
// it. nothing, with *Offset unchanged, for bytes that end early or name a
// command that doesn't exist
std::optional<QueuedCommand> Decode(const std::vector<uint8_t>& Bytes,
                                    size_t* Offset);

// one peer's commands for a tick, as its bundle carries them (Lockstep.h)
std::vector<uint8_t> EncodeAll(const std::vector<QueuedCommand>& Commands);
// nothing unless every byte is part of a command
std::optional<std::vector<QueuedCommand>> DecodeAll(
    const std::vector<uint8_t>& Bytes);

}  // namespace CommandCodec
