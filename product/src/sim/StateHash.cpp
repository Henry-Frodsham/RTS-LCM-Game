// Copyright (c) 2026 Henry Frodsham
#include "sim/StateHash.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "sim/CityHousing.h"
#include "sim/CityBuildings.h"
#include "sim/CityPopulation.h"
#include "sim/CityResources.h"
#include "sim/Caravans.h"
#include "sim/Roads.h"
#include "sim/Treasury.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/TransformComponent.h"
#include "sim/TraversalComponents.h"
#include "sim/UnitComponents.h"
#include "sim/Villages.h"

namespace {
// 64 bit FNV-1a: small, fast, and the same everywhere
class Fnv1a {
 public:
  template <typename T>
  void Add(const T& Value) {
    unsigned char Bytes[sizeof(T)];
    std::memcpy(Bytes, &Value, sizeof(T));
    for (unsigned char Byte : Bytes) {
      Hash = (Hash ^ Byte) * 0x100000001b3ull;
    }
  }
  // a vector's contents, not where they are kept
  template <typename T>
  void Add(const std::vector<T>& Values) {
    Add(Values.size());
    for (const T& Value : Values) Add(Value);
  }
  // field by field: a stake's padding would differ between machines
  void Add(const Stake& Holder) {
    Add(Holder.City);
    Add(Holder.Class);
    Add(Holder.Paid);
  }
  void Add(const QueuedLevel& Level) {
    Add(Level.Building);
    Add(Level.Funders);
    Add(Level.Ticket);
  }
  void Add(const Vec3& V) {
    Add(V.x);
    Add(V.y);
    Add(V.z);
  }
  uint64_t Value() const { return Hash; }

 private:
  uint64_t Hash = 0xcbf29ce484222325ull;
};
}  // namespace

uint64_t HashSimulation(const entt::registry& Registry) {
  // in entity order, not the order EnTT happens to store them in
  std::vector<entt::entity> Entities;
  for (const entt::entity Entity : Registry.view<TransformComponent>()) {
    Entities.push_back(Entity);
  }
  std::sort(Entities.begin(), Entities.end());

  Fnv1a Hash;
  for (const entt::entity Entity : Entities) {
    Hash.Add(static_cast<uint32_t>(Entity));
    const auto& Transform = Registry.get<TransformComponent>(Entity);
    Hash.Add(Transform.Position);
    Hash.Add(Transform.Up);
    if (const auto* Facing = Registry.try_get<FacingComponent>(Entity)) {
      Hash.Add(Facing->Forward);
    }
    if (const auto* Health = Registry.try_get<HealthComponent>(Entity)) {
      Hash.Add(Health->Health);
      Hash.Add(Health->MaxHealth);
    }
    if (const auto* Owner = Registry.try_get<OwnershipComponent>(Entity)) {
      Hash.Add(Owner->PlayerID);
    }
    if (const auto* City = Registry.try_get<CityPopulationComponent>(Entity)) {
      Hash.Add(City->Heads);
      Hash.Add(City->Mix);
      Hash.Add(City->TicksToNextPerson);
      Hash.Add(City->Met);
      Hash.Add(City->Living);
      Hash.Add(City->GrowthCredit);
      Hash.Add(City->Capacity);
      Hash.Add(City->Wages);
      Hash.Add(City->Invests);
      Hash.Add(City->Income);
      Hash.Add(City->Savings);
      Hash.Add(City->TicksToDrift);
    }
    if (const auto* Village = Registry.try_get<VillageComponent>(Entity)) {
      Hash.Add(Village->Parent);
      Hash.Add(Village->Spec.MaxPerCity);
      Hash.Add(Village->Spec.CapShare);
      Hash.Add(Village->Spec.Floor);
      Hash.Add(Village->Spec.FoodSlots);
      for (const int32_t Each : Village->Spec.Food) Hash.Add(Each);
      Hash.Add(Village->Spec.Construction);
      Hash.Add(Village->Spec.TradeDiscount);
    }
    if (const auto* City = Registry.try_get<CityProjectsComponent>(Entity)) {
      Hash.Add(City->Active);
      for (const int32_t Waiting : City->Queued) Hash.Add(Waiting);
      Hash.Add(City->QueuedAt);
      Hash.Add(City->Done);
    }
    if (const auto* City = Registry.try_get<CityZoneComponent>(Entity)) {
      Hash.Add(City->Radius);
    }
    if (const auto* City = Registry.try_get<CityBuildingsComponent>(Entity)) {
      Hash.Add(City->Levels);
      Hash.Add(City->MaxLevels);
      Hash.Add(City->Filled);
      Hash.Add(City->Staffed);
      Hash.Add(City->Losing);
      Hash.Add(City->Order);
      Hash.Add(City->TicksToRank);
      Hash.Add(City->Security);
      Hash.Add(City->Built);
      Hash.Add(City->PointCost);
      Hash.Add(City->Owners);
      Hash.Add(City->Queue);
      Hash.Add(City->Open);
      Hash.Add(City->QueueDone);
      Hash.Add(City->NextTicket);
      Hash.Add(City->Pool);
      Hash.Add(City->TradeWorth);
      Hash.Add(City->Traded);
      Hash.Add(City->Stream);
      Hash.Add(City->Escrow);
      Hash.Add(City->Unbuilt);
      Hash.Add(City->Caravans);
      Hash.Add(City->WorkEvery);
      Hash.Add(City->TicksToWork);
    }
    // only a city with roads to build says anything, so a game with none
    // hashes as it did before there were any
    if (const auto* City = Registry.try_get<CityRoadsComponent>(Entity);
        City != nullptr && !City->Orders.empty()) {
      for (const RoadOrder& Order : City->Orders) {
        Hash.Add(Order.Ticket);
        Hash.Add(Order.From);
        Hash.Add(Order.Path);
        Hash.Add(Order.Next);
        Hash.Add(Order.Done);
        Hash.Add(Order.Joins);
        Hash.Add(Order.Join);
      }
    }
    if (const auto* City = Registry.try_get<CityStockComponent>(Entity)) {
      Hash.Add(City->Stock);
      Hash.Add(City->Storage);
      Hash.Add(City->Reserve);
      Hash.Add(City->Progress);
      Hash.Add(City->Used);
      Hash.Add(City->Prices);
      Hash.Add(City->Inbound);
      Hash.Add(City->Earning);
    }
    if (const auto* Caravan = Registry.try_get<CaravanComponent>(Entity)) {
      Hash.Add(Caravan->Home);
      Hash.Add(Caravan->Building);
      Hash.Add(Caravan->Market);
      Hash.Add(Caravan->Source);
      Hash.Add(Caravan->Stops);
      Hash.Add(Caravan->Leg);
      Hash.Add(Caravan->Good);
      Hash.Add(Caravan->Cargo);
      Hash.Add(Caravan->Purse);
      Hash.Add(Caravan->Expected);
    }
  }
  // every player's money, in player order (std::map)
  if (const Treasury* Books = Registry.ctx().find<Treasury>()) {
    Hash.Add(Books->Starting);
    for (const auto& [PlayerId, Money] : Books->Money) {
      Hash.Add(PlayerId);
      Hash.Add(Money);
    }
  }
  // every tile with a road, in the order they were built
  if (const RoadMap* Roads = Registry.ctx().find<RoadMap>();
      Roads != nullptr && !Roads->Tiles().empty()) {
    Hash.Add(Roads->Tiles());
  }
  return Hash.Value();
}
