// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <vector>  // NOLINT(build/include_order)

#include "DetachedRenderQueue.h"
#include "instance/Player.h"
#include "engine/sim/SimClock.h"
#include "engine/core/SimMath.h"
#include "engine/render/TickInterpolation.h"
#include "sim/SimTick.h"
#include "sim/UnitRenderEvent.h"
#include "sim/WorldManager.h"

// the simulation ticks 20 times a second and the render side draws far more
// often, so it draws each unit between the last two ticks' positions, by how
// far the clock is into the next tick

TEST_CASE("TickPositions - a new unit stands where it was made") {
  const TickPositions Motion(Vec3(1.f, 2.f, 3.f));
  CHECK(Motion.At(0.f) == Vec3(1.f, 2.f, 3.f));
  CHECK(Motion.At(0.5f) == Vec3(1.f, 2.f, 3.f));
}

TEST_CASE("TickPositions - a move only shows once its tick has ended") {
  TickPositions Motion(Vec3::Zero());
  Motion.MoveTo(Vec3(4.f, 0.f, 0.f));
  CHECK(Motion.At(1.f) == Vec3::Zero());

  Motion.EndTick();
  CHECK(Motion.At(0.f) == Vec3::Zero());
  CHECK(Motion.At(0.25f) == Vec3(1.f, 0.f, 0.f));
  CHECK(Motion.At(1.f) == Vec3(4.f, 0.f, 0.f));
}

TEST_CASE("TickPositions - a unit not moved in a tick settles where it is") {
  TickPositions Motion(Vec3::Zero());
  Motion.MoveTo(Vec3(4.f, 0.f, 0.f));
  Motion.EndTick();
  Motion.EndTick();
  CHECK(Motion.At(0.f) == Vec3(4.f, 0.f, 0.f));
  CHECK(Motion.At(0.5f) == Vec3(4.f, 0.f, 0.f));
}

TEST_CASE("TickPositions - only the last move in a tick counts") {
  TickPositions Motion(Vec3::Zero());
  Motion.MoveTo(Vec3(8.f, 0.f, 0.f));
  Motion.MoveTo(Vec3(2.f, 0.f, 0.f));
  Motion.EndTick();
  CHECK(Motion.At(1.f) == Vec3(2.f, 0.f, 0.f));
}

TEST_CASE("TickPositions - an alpha outside 0-1 is clamped") {
  TickPositions Motion(Vec3::Zero());
  Motion.MoveTo(Vec3(4.f, 0.f, 0.f));
  Motion.EndTick();
  CHECK(Motion.At(-1.f) == Vec3::Zero());
  CHECK(Motion.At(2.f) == Vec3(4.f, 0.f, 0.f));
}

TEST_CASE("SimClock - alpha is how far the clock is into the next tick") {
  SimClock Clock(kSimTickSeconds);
  CHECK(Clock.Alpha() == 0.f);
  Clock.Advance(kSimTickSeconds / 4.f);
  CHECK(Clock.Alpha() == doctest::Approx(0.25f));
  Clock.Advance(kSimTickSeconds);  // one tick runs, the quarter stays
  CHECK(Clock.Alpha() == doctest::Approx(0.25f));
  Clock.Advance(kSimTickSeconds / 2.f);
  CHECK(Clock.Alpha() == doctest::Approx(0.75f));
  CHECK(Clock.Alpha() < 1.f);
}

// the render side moves positions on by a tick when it sees the tick end, so
// the end has to arrive behind everything the tick sent
TEST_CASE("WorldManager - every step ends by telling the render side its tick "
          "is over, after the tick's own events") {
  DetachedRenderQueue NoRenderer;
  WorldManager WM(NoRenderer.Links());
  Player Owner(1);

  std::vector<int> Order;  // 1 for anything else, 2 for the tick's end
  NoRenderer.Bus.Subscribe<SyncUnitIndicatorsEvent>(
      [&Order](const SyncUnitIndicatorsEvent&) { Order.push_back(1); });
  NoRenderer.Bus.Subscribe<SimTickEndedEvent>(
      [&Order](const SimTickEndedEvent&) { Order.push_back(2); });

  WM.Step();
  WM.Step();
  NoRenderer.Queue.Dispatch();

  CHECK(Order == std::vector<int>{1, 2, 1, 2});
}
