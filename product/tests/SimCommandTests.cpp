// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <random>
#include <utility>
#include <variant>
#include <vector>

#include <entt/entt.hpp>

#include "DetachedRenderQueue.h"
#include "sim/ECSHelper.h"
#include "engine/core/ErrorReporter.h"
#include "sim/SimCommand.h"

// the simulation's inbox holds commands as plain data (SimCommand.h) and
// hands them over a tick at a time, in a fixed order. these check the inbox
// itself; what each command does is checked with its handler
// (EntitySpawnTests, ClickSelectionTests, SimulationGlobeTests and so on)

TEST_CASE("CommandInbox - hands over what was queued once, stamped with "
         "its tick, player and sequence") {
  CommandInbox Inbox;
  Inbox.Enqueue(ClearSelectionCommand(1));
  Inbox.Enqueue(CancelPathPreviewCommand(1));
  Inbox.Enqueue(DestroyEntityCommand(entt::entity{7}, 3));

  const std::vector<QueuedCommand> Taken = Inbox.Take();
  REQUIRE(Taken.size() == 3);
  CHECK(std::holds_alternative<ClearSelectionCommand>(Taken[0].Command));
  CHECK(std::holds_alternative<CancelPathPreviewCommand>(Taken[1].Command));
  REQUIRE(std::holds_alternative<DestroyEntityCommand>(Taken[2].Command));
  CHECK(std::get<DestroyEntityCommand>(Taken[2].Command).Entity ==
        entt::entity{7});

  for (const QueuedCommand& Queued : Taken) {
    CHECK_EQ(Queued.Tick, 0);
    CHECK(Queued.PlayerId == PlayerOf(Queued.Command));
  }
  CHECK_EQ(Taken[0].Sequence, 0);
  CHECK_EQ(Taken[1].Sequence, 1);
  CHECK_EQ(Taken[2].Sequence, 0);  // player 3's first

  CHECK(Inbox.Take().empty());
}

TEST_CASE("CommandInbox - a command queued after a take is for the next "
         "tick, and its player's sequence carries on") {
  CommandInbox Inbox;
  Inbox.Enqueue(ClearSelectionCommand(1));
  const std::vector<QueuedCommand> First = Inbox.Take();
  Inbox.Enqueue(ClearSelectionCommand(1));
  Inbox.Enqueue(ClearSelectionCommand(2));
  const std::vector<QueuedCommand> Second = Inbox.Take();

  REQUIRE(First.size() == 1);
  CHECK_EQ(First[0].Tick, 0);
  CHECK_EQ(First[0].Sequence, 0);
  REQUIRE(Second.size() == 2);
  CHECK_EQ(Second[0].Tick, 1);
  CHECK_EQ(Second[0].PlayerId, 1);
  CHECK_EQ(Second[0].Sequence, 1);
  CHECK_EQ(Second[1].Tick, 1);
  CHECK_EQ(Second[1].PlayerId, 2);
  CHECK_EQ(Second[1].Sequence, 0);

  // an empty tick still counts
  CHECK(Inbox.Take().empty());
  Inbox.Enqueue(ClearSelectionCommand(1));
  const std::vector<QueuedCommand> Fourth = Inbox.Take();
  REQUIRE(Fourth.size() == 1);
  CHECK_EQ(Fourth[0].Tick, 3);
}

TEST_CASE("CommandInbox - a tick's commands come out by player, then in the "
         "order each player gave them, whatever order they were queued in") {
  CommandInbox Inbox;
  Inbox.Enqueue(DestroyEntityCommand(entt::entity{20}, 2));
  Inbox.Enqueue(DestroyEntityCommand(entt::entity{10}, 1));
  Inbox.Enqueue(DestroyEntityCommand(entt::entity{21}, 2));
  Inbox.Enqueue(DestroyEntityCommand(entt::entity{30}, 3));
  Inbox.Enqueue(DestroyEntityCommand(entt::entity{11}, 1));

  std::vector<entt::entity> Order;
  for (const QueuedCommand& Queued : Inbox.Take()) {
    Order.push_back(std::get<DestroyEntityCommand>(Queued.Command).Entity);
  }
  CHECK(Order == std::vector<entt::entity>{entt::entity{10}, entt::entity{11},
                                           entt::entity{20}, entt::entity{21},
                                           entt::entity{30}});
}

namespace {
// every player's commands, sent in the order Turns says: each entry is the
// player who sends their next command. what several instance threads racing
// for the lock could do, chosen by the test instead of the scheduler
std::vector<QueuedCommand> SendInTurn(const std::vector<int>& Turns,
                                      int Players) {
  CommandInbox Inbox;
  std::vector<uint32_t> Sent(Players, 0);
  for (int Player : Turns) {
    // the entity carries the order the player sent it in
    Inbox.Enqueue(DestroyEntityCommand(
        static_cast<entt::entity>(Sent[Player]++), Player));
  }
  return Inbox.Take();
}
}  // namespace

TEST_CASE("CommandInbox - commands from several players arrive in the same "
         "order however their sends interleaved") {
  constexpr int kPlayers = 4;
  constexpr int kPerPlayer = 50;

  // all of one player then the next, last player first; round robin; and
  // a fixed shuffle. mt19937's output is fixed by the standard, and the
  // swaps are done here rather than by std::shuffle, whose algorithm each
  // standard library chooses, so the order is the same everywhere
  std::vector<std::vector<int>> Orders(3);
  for (int Player = kPlayers - 1; Player >= 0; --Player) {
    Orders[0].insert(Orders[0].end(), kPerPlayer, Player);
  }
  for (int i = 0; i < kPerPlayer; ++i) {
    for (int Player = 0; Player < kPlayers; ++Player) {
      Orders[1].push_back(Player);
    }
  }
  Orders[2] = Orders[1];
  std::mt19937 Shuffler(12345u);
  for (std::size_t i = Orders[2].size() - 1; i > 0; --i) {
    std::swap(Orders[2][i], Orders[2][Shuffler() % (i + 1)]);
  }

  for (const std::vector<int>& Turns : Orders) {
    const std::vector<QueuedCommand> Taken = SendInTurn(Turns, kPlayers);
    REQUIRE(Taken.size() == kPlayers * kPerPlayer);
    for (std::size_t i = 0; i < Taken.size(); ++i) {
      const int Player = static_cast<int>(i) / kPerPlayer;
      const uint32_t Sent = static_cast<uint32_t>(i) % kPerPlayer;
      const DestroyEntityCommand& Destroy =
          std::get<DestroyEntityCommand>(Taken[i].Command);
      REQUIRE(Destroy.PlayerId == Player);
      REQUIRE(static_cast<uint32_t>(Destroy.Entity) == Sent);
      REQUIRE(Taken[i].Sequence == Sent);
    }
  }
}

TEST_CASE("ECSHelper - two players' spawns in one tick are built in player "
         "order, so their entities are the same whichever was queued first") {
  // built twice, with the players' commands queued in opposite orders
  auto BuildBoth = [](bool RivalFirst) {
    entt::registry Registry;
    ErrorReporter Reporter;
    DetachedRenderQueue NoRenderer;
    ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());
    auto Spawn = [](int Player) {
      return SpawnUnitCommand("order_unit", "unit.gltf", "order_unit_ent",
                              Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
                              {BiomeType::Plains}, 50.f, 1.f, 1.f, Player,
                              1.f);
    };
    if (RivalFirst) {
      Factory.CommandQueue->Enqueue(Spawn(2));
      Factory.CommandQueue->Enqueue(Spawn(1));
    } else {
      Factory.CommandQueue->Enqueue(Spawn(1));
      Factory.CommandQueue->Enqueue(Spawn(2));
    }
    Factory.ApplyQueuedCommands();

    std::vector<std::pair<entt::entity, int>> Owners;
    for (const auto [Unit, Owner] :
         Registry.view<const OwnershipComponent>().each()) {
      Owners.emplace_back(Unit, Owner.PlayerID);
    }
    std::sort(Owners.begin(), Owners.end());
    return Owners;
  };

  const auto InOrder = BuildBoth(false);
  const auto Reversed = BuildBoth(true);
  REQUIRE(InOrder.size() == 2);
  CHECK_EQ(InOrder[0].second, 1);  // the first entity made is player 1's
  CHECK_EQ(InOrder[1].second, 2);
  CHECK(InOrder == Reversed);
}

TEST_CASE("ECSHelper - a command applied directly is handled the same as one "
         "queued and taken by a tick") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());

  const SpawnUnitCommand Spawn(
      "inbox_unit", "unit.gltf", "inbox_unit_ent", Vec3(0.f, 1.f, 0.f),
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
