// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <entt/entt.hpp>
#include <thread>
#include <variant>
#include <vector>

#include "DetachedRenderQueue.h"
#include "ECSHelper.h"
#include "ErrorReporter.h"
#include "SimCommand.h"

// the simulation's inbox holds commands as plain data (SimCommand.h) and
// hands them over a tick at a time. these check the inbox itself; what each
// command does is checked with its handler (EntitySpawnTests,
// ClickSelectionTests, SimulationGlobeTests and so on)

namespace {
int PlayerOf(const SimCommand& Command) {
  return std::visit([](const auto& C) { return C.PlayerId; }, Command);
}
}  // namespace

TEST_CASE("CommandInbox - hands over what was queued, oldest first, once") {
  CommandInbox Inbox;
  Inbox.Enqueue(ClearSelectionCommand(1));
  Inbox.Enqueue(CancelPathPreviewCommand(2));
  Inbox.Enqueue(DestroyEntityCommand(entt::entity{7}, 3));

  const std::vector<SimCommand> Taken = Inbox.Take();
  REQUIRE(Taken.size() == 3);
  CHECK(std::holds_alternative<ClearSelectionCommand>(Taken[0]));
  CHECK(std::holds_alternative<CancelPathPreviewCommand>(Taken[1]));
  REQUIRE(std::holds_alternative<DestroyEntityCommand>(Taken[2]));
  CHECK(std::get<DestroyEntityCommand>(Taken[2]).Entity == entt::entity{7});
  CHECK(PlayerOf(Taken[2]) == 3);

  CHECK(Inbox.Take().empty());
}

TEST_CASE("CommandInbox - a command queued after a take waits for the next") {
  CommandInbox Inbox;
  Inbox.Enqueue(ClearSelectionCommand(1));
  const std::vector<SimCommand> First = Inbox.Take();
  Inbox.Enqueue(ClearSelectionCommand(2));

  REQUIRE(First.size() == 1);
  CHECK(PlayerOf(First[0]) == 1);
  const std::vector<SimCommand> Second = Inbox.Take();
  REQUIRE(Second.size() == 1);
  CHECK(PlayerOf(Second[0]) == 2);
}

TEST_CASE("CommandInbox - commands from several threads all arrive, each "
         "thread's in the order it queued them") {
  constexpr int kThreads = 4;
  constexpr int kPerThread = 2000;
  CommandInbox Inbox;

  std::vector<std::thread> Senders;
  for (int Player = 0; Player < kThreads; ++Player) {
    Senders.emplace_back([&Inbox, Player] {
      for (int i = 0; i < kPerThread; ++i) {
        // the entity carries the order it was sent in
        Inbox.Enqueue(DestroyEntityCommand(
            static_cast<entt::entity>(static_cast<uint32_t>(i)), Player));
      }
    });
  }
  for (std::thread& Sender : Senders) {
    Sender.join();
  }

  const std::vector<SimCommand> Taken = Inbox.Take();
  REQUIRE(Taken.size() == kThreads * kPerThread);
  std::vector<uint32_t> NextFrom(kThreads, 0);
  for (const SimCommand& Command : Taken) {
    const DestroyEntityCommand& Destroy =
        std::get<DestroyEntityCommand>(Command);
    CHECK(static_cast<uint32_t>(Destroy.Entity) == NextFrom[Destroy.PlayerId]);
    ++NextFrom[Destroy.PlayerId];
  }
}

TEST_CASE("ECSHelper - a command applied directly is handled the same as one "
         "queued and taken by a tick") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());

  const SpawnUnitCommand Spawn(
      "inbox_unit", "unit.mesh", "inbox_unit_ent", Vec3(0.f, 1.f, 0.f),
      Vec3::UnitY(), {BiomeType::Plains}, 50.f, 1.f, 1.f, 5, 1.f);
  Factory.Apply(Spawn);
  Factory.CommandQueue->Enqueue(Spawn);
  CHECK(Registry.view<OwnershipComponent>().size() == 1);
  Factory.ApplyQueuedCommands();

  std::vector<entt::entity> Units;
  for (const entt::entity Unit : Registry.view<OwnershipComponent>()) {
    CHECK(Registry.get<OwnershipComponent>(Unit).PlayerID == 5);
    CHECK(Registry.get<HealthComponent>(Unit).Health == 50.f);
    Units.push_back(Unit);
  }
  REQUIRE(Units.size() == 2);

  // and a queued order reaches its handler too: only the owner's destroy acts
  Factory.CommandQueue->Enqueue(DestroyEntityCommand(Units[0], 6));
  Factory.CommandQueue->Enqueue(DestroyEntityCommand(Units[1], 5));
  Factory.ApplyQueuedCommands();
  CHECK(Registry.valid(Units[0]));
  CHECK_FALSE(Registry.valid(Units[1]));
}
