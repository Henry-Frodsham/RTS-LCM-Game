// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cmath>

#include "sim/CommonGameObjectComponents.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/TraversalComponents.h"
#include "sim/UnitComponents.h"

namespace {
entt::entity Place(entt::registry* Registry, float X, int Owner) {
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Vec3(X, 0.f, 0.f),
                                        Vec3(0.f, 1.f, 0.f));
  Registry->emplace<HealthComponent>(Entity, 50.f, 100.f);
  Registry->emplace<OwnershipComponent>(Entity, Owner);
  return Entity;
}
}  // namespace

TEST_CASE("HashSimulation - the same state gives the same hash, and an empty "
          "one a hash of its own") {
  entt::registry A, B, Empty;
  Place(&A, 1.f, 1);
  Place(&A, 2.f, 2);
  Place(&B, 1.f, 1);
  Place(&B, 2.f, 2);
  CHECK_EQ(HashSimulation(A), HashSimulation(B));
  CHECK_NE(HashSimulation(A), HashSimulation(Empty));
  CHECK_EQ(HashSimulation(Empty), HashSimulation(entt::registry{}));
}

TEST_CASE("HashSimulation - the order EnTT stores entities in doesn't "
          "matter") {
  entt::registry A, B;
  Place(&A, 1.f, 1);
  Place(&A, 2.f, 2);
  // the same entities, their transforms stored the other way round
  const entt::entity First = B.create(), Second = B.create();
  B.emplace<TransformComponent>(Second, Vec3(2.f, 0.f, 0.f),
                                Vec3(0.f, 1.f, 0.f));
  B.emplace<TransformComponent>(First, Vec3(1.f, 0.f, 0.f),
                                Vec3(0.f, 1.f, 0.f));
  B.emplace<HealthComponent>(Second, 50.f, 100.f);
  B.emplace<HealthComponent>(First, 50.f, 100.f);
  B.emplace<OwnershipComponent>(Second, 2);
  B.emplace<OwnershipComponent>(First, 1);
  CHECK_EQ(HashSimulation(A), HashSimulation(B));
}

TEST_CASE("HashSimulation - any change a player could see changes the hash, "
          "down to a float's last bit") {
  entt::registry Registry;
  const entt::entity Unit = Place(&Registry, 1.f, 1);
  const uint64_t Before = HashSimulation(Registry);

  auto& Health = Registry.get<HealthComponent>(Unit);
  Health.Health = std::nextafter(Health.Health, 0.f);
  CHECK_NE(HashSimulation(Registry), Before);
  Health.Health = 50.f;
  CHECK_EQ(HashSimulation(Registry), Before);

  Registry.get<OwnershipComponent>(Unit).PlayerID = 2;
  CHECK_NE(HashSimulation(Registry), Before);
  Registry.get<OwnershipComponent>(Unit).PlayerID = 1;

  Registry.emplace<FacingComponent>(Unit, Vec3(1.f, 0.f, 0.f));
  CHECK_NE(HashSimulation(Registry), Before);
}
