// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cstdint>

#include "CloseCities.h"
#include "DetachedRenderQueue.h"
#include "TestGlobe.h"
#include "sim/FuzzOrders.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/WorldManager.h"

namespace {
struct Played {
  uint64_t Hash;
  std::size_t Things;
};

// a world run for Ticks ticks with a random player's hand in it
Played Play(uint64_t Seed, int Ticks) {
  DetachedRenderQueue NoRenderer;
  SimulationLinks Links = NoRenderer.Links();
  Links.World = &TestGlobe();
  WorldManager WM(Links);
  AllowCloseCities(&WM);
  FuzzOrders Orders(Seed);
  for (int Tick = 0; Tick < Ticks; ++Tick) {
    if (Tick % 5 == 0) Orders.Give(&WM, 1);
    WM.Step();
  }
  return {HashSimulation(WM.GetRegistry()),
          WM.GetRegistry().view<TransformComponent>().size()};
}
}  // namespace

TEST_CASE("FuzzOrders - the same seed gives the same game") {
  const Played First = Play(11, 400);
  const Played Again = Play(11, 400);
  CHECK_EQ(First.Hash, Again.Hash);
  CHECK_EQ(First.Things, Again.Things);
}

// hashes taken from the Windows Debug build. a Release build, or Linux's, that
// plays the same orders to another end computes some part of the game (its
// cities, caravans and roads included) differently: undefined behaviour,
// uninitialised memory or a float rounded another way
TEST_CASE("FuzzOrders - a game ends the same in every build") {
  CHECK_EQ(Play(11, 2000).Hash, 0x5caaa9d7c2c17d21ull);
  CHECK_EQ(Play(12, 2000).Hash, 0x5728c0b0a9bdf1daull);
  CHECK_EQ(Play(13, 2000).Hash, 0x9eb599070adbd3bbull);
}

TEST_CASE("FuzzOrders - the orders reach the world, and another seed gives "
          "another game") {
  const Played One = Play(11, 400);
  const Played Other = Play(12, 400);
  CHECK_GT(One.Things, 0u);
  CHECK_NE(One.Hash, Other.Hash);
}

TEST_CASE("FuzzOrders - with no globe there is nothing to give") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  FuzzOrders Orders(1);
  for (int Tick = 0; Tick < 20; ++Tick) {
    Orders.Give(&WM, 1);
    WM.Step();
  }
  CHECK_EQ(WM.GetRegistry().view<TransformComponent>().size(), 0u);
}
