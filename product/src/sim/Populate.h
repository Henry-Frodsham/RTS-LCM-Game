// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <string>

#include "sim/WorldManager.h"

// queues Count of a blueprint for PlayerId, each on a tile its biomes allow,
// picked from Seed (the same seed gives the same places). for measuring: the
// drive tool uses it to stand a crowd or a country in the world without
// playing there (tools/drive.py populate). the spawns go on the command
// queue like a player's, so they are made on the next tick. returns how many
// were queued: none for a name the catalogue lacks, or before there is a
// globe. units are placed as they are, with no city to train them or price
// to pay. a city is placed as a player would, so it needs the money and a
// selection that offers it (none is the usual one). world thread, or while
// no tick is running
int QueuePopulation(WorldManager* World, int PlayerId,
                    const std::string& Blueprint, int Count, uint64_t Seed);
