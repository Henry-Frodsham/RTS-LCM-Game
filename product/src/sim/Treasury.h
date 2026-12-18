// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <map>

#include <entt/entt.hpp>

// each player's money. the simulation's, so every lockstep peer agrees on
// it (StateHash.cpp), kept in the registry's context. a player nobody has
// paid or charged yet has Starting, and isn't written down until they are,
// so reading a player's money never changes the simulation
struct Treasury {
  int64_t Starting = 0;
  std::map<int32_t, int64_t> Money;
};

// what every player starts with (EntityCatalogue::StartingMoney)
void SetStartingMoney(entt::registry* Registry, int64_t Starting);

int64_t MoneyOf(const entt::registry& Registry, int32_t PlayerId);

void AddMoney(entt::registry* Registry, int32_t PlayerId, int64_t Amount);

// forgets every player's money: each is back to Starting, as before anyone
// was paid or charged. the game they were paid in is over
void ClearMoney(entt::registry* Registry);

// takes Amount from PlayerId. false, taking nothing, if they have less
bool Spend(entt::registry* Registry, int32_t PlayerId, int64_t Amount);
