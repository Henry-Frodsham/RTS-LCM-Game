// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cmath>
#include <string>

#include "CloseCities.h"
#include "DetachedRenderQueue.h"
#include "TestGlobe.h"
#include "sim/Populate.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/Treasury.h"
#include "sim/WorldManager.h"

namespace {
struct Populated {
  int Queued;
  std::size_t Things;
  uint64_t Hash;
};

Populated Fill(const std::string& Blueprint, int Count, uint64_t Seed) {
  DetachedRenderQueue NoRenderer;
  SimulationLinks Links = NoRenderer.Links();
  Links.World = &TestGlobe();
  WorldManager WM(Links);
  const int Queued = QueuePopulation(&WM, 1, Blueprint, Count, Seed);
  WM.Step();
  return {Queued, WM.GetRegistry().view<TransformComponent>().size(),
          HashSimulation(WM.GetRegistry())};
}
}  // namespace

TEST_CASE("Populate - units asked for are queued and made on the next tick") {
  const Populated Crowd = Fill("unit", 25, 3);
  CHECK_EQ(Crowd.Queued, 25);
  CHECK_EQ(Crowd.Things, 25u);
}

TEST_CASE("Populate - the same seed gives the same places, another differs") {
  CHECK_EQ(Fill("unit", 10, 3).Hash, Fill("unit", 10, 3).Hash);
  CHECK_NE(Fill("unit", 10, 3).Hash, Fill("unit", 10, 4).Hash);
}

TEST_CASE("Populate - a blueprint the catalogue lacks queues nothing") {
  const Populated None = Fill("no such thing", 10, 3);
  CHECK_EQ(None.Queued, 0);
  CHECK_EQ(None.Things, 0u);
}

TEST_CASE("Populate - none is none, and no globe is nothing") {
  CHECK_EQ(Fill("unit", 0, 3).Queued, 0);
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  CHECK_EQ(QueuePopulation(&WM, 1, "unit", 5, 3), 0);
}

TEST_CASE("Populate - a cluster stands within its angle of one place") {
  DetachedRenderQueue NoRenderer;
  SimulationLinks Links = NoRenderer.Links();
  Links.World = &TestGlobe();
  WorldManager WM(Links);
  CHECK_EQ(QueuePopulation(&WM, 1, "unit", 10, 3, 45.f), 10);
  WM.Step();
  const auto Things = WM.GetRegistry().view<const TransformComponent>();
  REQUIRE_EQ(Things.size(), 10u);
  // all of them are within twice the angle of the first
  const float Reach = std::cos(90.f * 3.14159265f / 180.f);
  Vec3 First = Things.get<const TransformComponent>(*Things.begin()).Position;
  const Vec3 Centre = TestGlobe().GetCenter();
  for (const entt::entity Each : Things) {
    const Vec3 At = Things.get<const TransformComponent>(Each).Position;
    CHECK_GE((At - Centre).Normalised().Dot((First - Centre).Normalised()),
             Reach);
  }
}

TEST_CASE("Populate - a group move orders the units that can walk there") {
  DetachedRenderQueue NoRenderer;
  SimulationLinks Links = NoRenderer.Links();
  Links.World = &TestGlobe();
  WorldManager WM(Links);
  QueuePopulation(&WM, 1, "unit", 20, 3, 90.f);
  WM.Step();
  CHECK_EQ(QueueGroupMove(&WM, 1, 5, 7), 5);
  CHECK_EQ(QueueGroupMove(&WM, 2, 5, 7), 0);  // nobody else's units
  const uint64_t Before = HashSimulation(WM.GetRegistry());
  for (int Tick = 0; Tick < 40; ++Tick) WM.Step();
  CHECK_NE(HashSimulation(WM.GetRegistry()), Before);
}

TEST_CASE("Populate - a city is selected by index, or refused") {
  DetachedRenderQueue NoRenderer;
  SimulationLinks Links = NoRenderer.Links();
  Links.World = &TestGlobe();
  WorldManager WM(Links);
  AllowCloseCities(&WM);
  CHECK_FALSE(QueueSelectCity(&WM, 1, 0));
  AddMoney(&WM.GetRegistry(), 1, 100000);
  QueuePopulation(&WM, 1, "city", 2, 3);
  WM.Step();
  CHECK(QueueSelectCity(&WM, 1, 1));
  CHECK_FALSE(QueueSelectCity(&WM, 1, 2));
  CHECK_FALSE(QueueSelectCity(&WM, 1, -1));
  CHECK_FALSE(QueueSelectCity(&WM, 2, 0));
}
