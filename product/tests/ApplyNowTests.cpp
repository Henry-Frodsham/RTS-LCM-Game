// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>

#include "DetachedRenderQueue.h"
#include "engine/core/SimMath.h"
#include "sim/SimCommand.h"
#include "sim/UnitRenderEvent.h"
#include "sim/WorldManager.h"

// offline, the main loop applies commands as soon as they are queued
// (WorldManager::ApplyCommandsNow) rather than waiting up to a tick, so a
// click shows its selection the next frame. it applies them and nothing more:
// no time passes for the world

namespace {
const Vec3 kSurfaceNormal(0.f, 1.f, 0.f);

SpawnUnitCommand Soldier(const std::string& Name, const Vec3& At, int Owner) {
  return SpawnUnitCommand(Name, "unit.gltf", Name + "_ent", At,
                          kSurfaceNormal, {BiomeType::Plains}, 100.f, 1.f,
                          25.f, Owner, 1.f);
}

// counts what the simulation sends the render side
struct Watched {
  DetachedRenderQueue Render;
  int Snapshots = 0;
  int TicksEnded = 0;

  Watched() {
    Render.Bus.Subscribe<SyncUnitIndicatorsEvent>(
        [this](const SyncUnitIndicatorsEvent&) { ++Snapshots; });
    Render.Bus.Subscribe<SimTickEndedEvent>(
        [this](const SimTickEndedEvent&) { ++TicksEnded; });
  }
  void Drain() { Render.Queue.Dispatch(); }
};
}  // namespace

TEST_CASE("CommandInbox - is empty until something is queued, and again "
          "once it is taken") {
  CommandInbox Inbox;
  CHECK(Inbox.Empty());
  Inbox.Enqueue(ClearSelectionCommand(1));
  CHECK_FALSE(Inbox.Empty());
  Inbox.Take();
  CHECK(Inbox.Empty());
}

TEST_CASE("ApplyCommandsNow - a queued command takes effect without a tick, "
          "and the render side is shown the result") {
  Watched Watch;
  WorldManager WM(Watch.Render.Links());

  WM.CompFactory->CommandQueue->Enqueue(
      Soldier("now_a", Vec3(0.f, 0.f, -5.f), 1));
  REQUIRE(WM.ApplyCommandsNow());
  Watch.Drain();

  CHECK(WM.CompFactory->CommandQueue->Empty());
  CHECK_EQ(WM.GetRegistry().view<HealthComponent>().size(), 1);
  CHECK_EQ(Watch.Snapshots, 1);
  CHECK_EQ(Watch.TicksEnded, 0);
}

TEST_CASE("ApplyCommandsNow - no time passes: enemies side by side don't "
          "fight until a tick runs") {
  Watched Watch;
  WorldManager WM(Watch.Render.Links());
  const Vec3 At(0.f, 0.f, -5.f);
  WM.CompFactory->CommandQueue->Enqueue(Soldier("now_red", At, 1));
  WM.CompFactory->CommandQueue->Enqueue(Soldier("now_blue", At, 2));
  REQUIRE(WM.ApplyCommandsNow());

  auto Health = WM.GetRegistry().view<HealthComponent>();
  for (const entt::entity Unit : Health) {
    CHECK_EQ(Health.get<HealthComponent>(Unit).Health, 100.f);
  }

  WM.Step();
  bool Hurt = false;
  for (const entt::entity Unit : Health) {
    Hurt |= Health.get<HealthComponent>(Unit).Health < 100.f;
  }
  CHECK(Hurt);
}

TEST_CASE("ApplyCommandsNow - with nothing queued it changes nothing") {
  Watched Watch;
  WorldManager WM(Watch.Render.Links());
  REQUIRE(WM.ApplyCommandsNow());
  Watch.Drain();
  CHECK(WM.GetRegistry().view<HealthComponent>().empty());
  CHECK_EQ(Watch.TicksEnded, 0);
}

TEST_CASE("ApplyLocalCommands - applies only this machine's commands, and "
          "leaves the shared ones for their tick") {
  Watched Watch;
  WorldManager WM(Watch.Render.Links());
  WM.CompFactory->CommandQueue->Enqueue(
      Soldier("local_a", Vec3(0.f, 0.f, -5.f), 1));
  WM.CompFactory->LocalQueue->Enqueue(ClearSelectionCommand(1));

  REQUIRE(WM.ApplyLocalCommands());
  Watch.Drain();
  CHECK(WM.CompFactory->LocalQueue->Empty());
  CHECK_FALSE(WM.CompFactory->CommandQueue->Empty());
  CHECK(WM.GetRegistry().view<HealthComponent>().empty());
  CHECK_EQ(Watch.Snapshots, 1);

  WM.Step();
  CHECK_EQ(WM.GetRegistry().view<HealthComponent>().size(), 1);
}

TEST_CASE("ApplyLocalCommands - a tick applies what is waiting locally too") {
  Watched Watch;
  WorldManager WM(Watch.Render.Links());
  WM.CompFactory->LocalQueue->Enqueue(ClearSelectionCommand(1));
  WM.Step();
  CHECK(WM.CompFactory->LocalQueue->Empty());
}
