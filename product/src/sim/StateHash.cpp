// Copyright (c) 2026 Henry Frodsham
#include "sim/StateHash.h"

#include <algorithm>
#include <cstring>
#include <vector>

#include "sim/CityPopulation.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/TransformComponent.h"
#include "sim/TraversalComponents.h"
#include "sim/UnitComponents.h"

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
    }
  }
  return Hash.Value();
}
