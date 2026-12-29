// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "sim/CityBuildings.h"
#include "sim/CityResources.h"

// villages (docs/CityEconomy.md, milestone 3): small settlements bound to a
// city. a village is the same settlement entity as a city, with the same
// market, people, buildings and caravans, and a VillageComponent naming the
// city it is bound to. what differs is data: its blueprint's "village"

// as a village's blueprint gives it: the most villages one city may have, and
// the people a village holds: CapShare percent of its parent city's heads,
// and never fewer than Floor. one is founded with at most Radius tiles of
// open ground between its zone and its parent's, however far the parent's has
// grown, costs its player Cost, and takes its first heads from its parent:
// Settlers of them, by the village's mix. up to FoodSlots of its idle
// peasants work its own land, no building needed, each making Food a minute
// (hundredths of each good, as a building's PerMinute). it builds its queued
// levels itself, Construction hundredths of a point a minute. a caravan's
// trip between it and its parent costs TradeDiscount percent less
struct VillageSpec {
  int32_t MaxPerCity = 0;
  int32_t CapShare = 0;
  int32_t Floor = 0;
  int32_t Radius = 0;
  int64_t Cost = 0;
  int32_t Settlers = 0;
  int32_t FoodSlots = 0;
  ResourceCounts Food;
  int32_t Construction = 0;
  int32_t TradeDiscount = 0;
  bool operator==(const VillageSpec&) const = default;
};

struct VillageComponent {
  // the city it is bound to
  entt::entity Parent = entt::null;
  VillageSpec Spec;
};

// a city that may found villages from the blueprint called Blueprint
struct FoundsVillagesComponent {
  std::string Blueprint;
};

// the villages bound to City, in entity order
std::vector<entt::entity> VillagesOf(const entt::registry& Registry,
                                     entt::entity City);

// the people a village of Spec holds when its parent has ParentHeads
int32_t VillageCapacity(const VillageSpec& Spec, int32_t ParentHeads);

// the percent off a caravan trip between A and B: a village's discount with
// its parent, either way round, and none between any others
int32_t TradeDiscount(const entt::registry& Registry, entt::entity A,
                      entt::entity B);

// what is wrong in City's villages, for its tab (FindProblems): each village
// short of a basic good, and each holding all the people its cap allows,
// Subject its index in VillagesOf
std::vector<CityProblem> VillageProblems(const entt::registry& Registry,
                                         entt::entity City);

// each village's capacity, from its parent's heads as they are now, and its
// owner, its parent's. a caravan's owner is its home's. a village whose
// parent is gone keeps its floor and its last owner
void BindVillages(entt::registry* Registry);
