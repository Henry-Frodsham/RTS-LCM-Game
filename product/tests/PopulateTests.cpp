// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>

#include "DetachedRenderQueue.h"
#include "TestGlobe.h"
#include "sim/Populate.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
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
