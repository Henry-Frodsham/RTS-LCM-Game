// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>

#include <entt/entt.hpp>

// a fingerprint of the simulation's state, for peers in lockstep to compare:
// two simulations that have applied the same commands from the same start
// give the same hash, and one that has drifted (a desync) almost surely
// doesn't. it covers what a player can see change: every entity with a
// position, in entity order, with where it is and which way is up, which way
// it faces, its health and its owner. floats are hashed by their bits, so a
// difference in the last bit counts
uint64_t HashSimulation(const entt::registry& Registry);
