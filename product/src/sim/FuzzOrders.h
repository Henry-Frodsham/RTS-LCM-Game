// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>

#include "engine/core/FuzzRandom.h"
#include "sim/WorldManager.h"

// random orders for the stability sweep (--fuzz): what a player with a
// restless hand might give, as commands on the simulation's own inboxes,
// so they go the way the player's do. most are meant to be refused (a city
// the player can't afford, a unit that isn't theirs, a road to nowhere): that
// the simulation stays up through them is what is being tried
class FuzzOrders {
 public:
  explicit FuzzOrders(uint64_t Seed) : Random(Seed) {}

  // queues up to a few orders for PlayerId. nothing before there is a globe.
  // world thread only: it reads the registry and the globe
  void Give(WorldManager* World, int PlayerId);

 private:
  FuzzRandom Random;
};
