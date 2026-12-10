// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "DetachedRenderQueue.h"
#include "net/Lockstep.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/WorldManager.h"

// lockstep runs every peer's simulation from the same commands: each peer's
// own are put off by the input delay and sent to the rest, and no tick runs
// until every peer's bundle for it is in. these pass bundles between peers
// in memory, in whatever order a test needs, and check the simulations stay
// the same state for state

namespace {
const Vec3 kPlace(0.5f, 0.f, -5.f);
const Vec3 kUp(0.f, 1.f, 0.f);

SpawnUnitCommand Unit(int Player, const char* Name) {
  return SpawnUnitCommand(Name, "unit.gltf", Name, kPlace, kUp,
                          {BiomeType::Plains}, 100.f, 10.f, 5.f, Player, 3.f);
}

QueuedCommand Given(SimCommand Command, uint32_t Sequence = 0) {
  return QueuedCommand{0, PlayerOf(Command), Sequence, std::move(Command)};
}

// one machine in the game: its simulation and its lockstep
struct Peer {
  DetachedRenderQueue NoRenderer;
  WorldManager World{NoRenderer.Links()};
  Lockstep Step;
  uint64_t Now = 0;
  std::optional<uint64_t> LastHash;

  Peer(int Id, std::set<int> Others, uint64_t Delay)
      : Step(Id, std::move(Others), Delay) {}

  // what this peer gives on its current tick, for sending
  TickBundle Give(std::vector<QueuedCommand> Commands) {
    return Step.Schedule(Now, std::move(Commands), LastHash);
  }

  // runs the current tick if every bundle for it is in
  bool TryTick() {
    if (!Step.Ready(Now)) return false;
    World.Step(Step.Take(Now));
    LastHash = HashSimulation(World.GetRegistry());
    ++Now;
    return true;
  }
};

// both peers give their commands for the tick, swap bundles and run it
void Lockstep2(Peer* A, Peer* B, std::vector<QueuedCommand> FromA = {},
               std::vector<QueuedCommand> FromB = {}) {
  TickBundle ToB = A->Give(std::move(FromA));
  TickBundle ToA = B->Give(std::move(FromB));
  A->Step.Receive(ToA);
  B->Step.Receive(ToB);
  REQUIRE(A->TryTick());
  REQUIRE(B->TryTick());
}
}  // namespace

TEST_CASE("Lockstep - a command is applied on every peer, input delay ticks "
          "after it was given") {
  Peer A(1, {2}, 2), B(2, {1}, 2);
  Lockstep2(&A, &B, {Given(Unit(1, "a1"))}, {Given(Unit(2, "b1"))});
  // given on tick 0, so nothing yet
  CHECK(A.World.GetRegistry().view<TransformComponent>().empty());
  Lockstep2(&A, &B);
  CHECK(A.World.GetRegistry().view<TransformComponent>().empty());
  // tick 2: both units, on both peers
  Lockstep2(&A, &B);
  CHECK_EQ(A.World.GetRegistry().view<TransformComponent>().size(), 2u);
  CHECK_EQ(B.World.GetRegistry().view<TransformComponent>().size(), 2u);
  CHECK_EQ(*A.LastHash, *B.LastHash);
}

TEST_CASE("Lockstep - no tick runs without every peer's bundle, and a late "
          "one lets it run") {
  Peer A(1, {2}, 1), B(2, {1}, 1);
  // tick 0 needs no bundles: nothing could have been given for it
  TickBundle ToB = A.Give({});
  CHECK(A.TryTick());
  // tick 1 waits for B's bundle
  A.Give({});
  CHECK_FALSE(A.TryTick());
  CHECK_FALSE(A.TryTick());
  TickBundle ToA = B.Give({});
  A.Step.Receive(ToA);
  CHECK(A.TryTick());
  CHECK_EQ(A.Now, 2u);
  (void)ToB;
}

TEST_CASE("Lockstep - the peers apply the same tick's commands in the same "
          "order, so the same entities come out on each") {
  Peer A(1, {2}, 1), B(2, {1}, 1);
  // each spawns two, given in the order 2 then 1 on peer B's side
  Lockstep2(&A, &B, {Given(Unit(1, "a1"), 0), Given(Unit(1, "a2"), 1)},
            {Given(Unit(2, "b2"), 1), Given(Unit(2, "b1"), 0)});
  Lockstep2(&A, &B);
  // player 1's first, each player's in its own order, on both peers
  auto Owners = [](const Peer& P) {
    std::vector<std::pair<uint32_t, int>> Out;
    for (auto [Entity, Owner] :
         P.World.GetRegistry().view<OwnershipComponent>().each()) {
      Out.emplace_back(static_cast<uint32_t>(Entity), Owner.PlayerID);
    }
    std::sort(Out.begin(), Out.end());
    return Out;
  };
  CHECK(Owners(A) == Owners(B));
  REQUIRE_EQ(Owners(A).size(), 4u);
  CHECK_EQ(Owners(A)[0].second, 1);
  CHECK_EQ(Owners(A)[2].second, 2);
}

TEST_CASE("Lockstep - the simulations stay the same state for state through "
          "a fight, and their hashes say so") {
  Peer A(1, {2}, 2), B(2, {1}, 2);
  Lockstep2(&A, &B, {Given(Unit(1, "a1"))}, {Given(Unit(2, "b1"))});
  for (int Tick = 0; Tick < 40; ++Tick) {
    Lockstep2(&A, &B);
    CAPTURE(Tick);
    REQUIRE_EQ(*A.LastHash, *B.LastHash);
  }
  CHECK_FALSE(A.Step.DesyncedAt().has_value());
  CHECK_FALSE(B.Step.DesyncedAt().has_value());
  // and the fight did change something: the hash moves tick to tick
  const uint64_t Before = *A.LastHash;
  Lockstep2(&A, &B);
  CHECK_NE(*A.LastHash, Before);
}

TEST_CASE("Lockstep - a peer whose simulation drifts is found out by the "
          "hashes, at the tick it drifted") {
  Peer A(1, {2}, 2), B(2, {1}, 2);
  Lockstep2(&A, &B, {Given(Unit(1, "a1"))}, {Given(Unit(2, "b1"))});
  for (int Tick = 0; Tick < 5; ++Tick) Lockstep2(&A, &B);

  // something outside the commands moves a unit on A only
  const entt::entity Moved =
      *A.World.GetRegistry().view<TransformComponent>().begin();
  A.World.CompFactory->TryGetComponent<TransformComponent>(Moved)
      ->Position.x += 0.001f;
  const uint64_t Drifted = A.Now;
  for (int Tick = 0; Tick < 5; ++Tick) Lockstep2(&A, &B);

  REQUIRE(A.Step.DesyncedAt().has_value());
  REQUIRE(B.Step.DesyncedAt().has_value());
  CHECK_EQ(*A.Step.DesyncedAt(), Drifted);
  CHECK_EQ(*B.Step.DesyncedAt(), Drifted);
}

TEST_CASE("Lockstep - bundles from strangers, from itself, or for ticks "
          "already run are dropped") {
  Peer A(1, {2}, 1), B(2, {1}, 1);
  Lockstep2(&A, &B);
  Lockstep2(&A, &B);

  TickBundle Stranger;
  Stranger.Tick = 3;
  Stranger.Peer = 9;
  Stranger.Commands = {Given(Unit(9, "x"))};
  A.Step.Receive(Stranger);
  TickBundle Old;
  Old.Tick = 1;
  Old.Peer = 2;
  Old.Commands = {Given(Unit(2, "late"))};
  A.Step.Receive(Old);
  TickBundle Self;
  Self.Tick = 2;
  Self.Peer = 1;
  Self.Commands = {Given(Unit(1, "forged"))};
  A.Step.Receive(Self);

  // tick 2 runs on the bundles that were real, and nothing dropped is in it
  A.Give({});
  REQUIRE(A.TryTick());
  CHECK(A.World.GetRegistry().view<TransformComponent>().empty());
}

TEST_CASE("Lockstep - a peer that leaves is waited for up to the tick the "
          "host chose, and not from it") {
  Peer A(1, {2}, 1), B(2, {1}, 1);
  A.Give({});
  REQUIRE(A.TryTick());
  // the host relayed B's bundles up to tick 1, so B counts until tick 2
  A.Step.Drop(2, 2);

  A.Give({});
  CHECK_FALSE(A.TryTick());
  A.Step.Receive(B.Give({}));
  CHECK(A.TryTick());

  A.Give({});
  CHECK(A.TryTick());
  CHECK_EQ(A.Now, 3u);
}

// the leaver's last bundle reaches one peer before the news and the other
// after it. dropping at the host's tick, both still apply it
TEST_CASE("Lockstep - peers that hear of a leave at different times apply "
          "the same commands") {
  Peer A(1, {2, 3}, 1), B(2, {1, 3}, 1), C(3, {1, 2}, 1);
  // everyone's bundles for tick 1, C's the last it sends
  const TickBundle FromA = A.Give({});
  const TickBundle FromB = B.Give({});
  const TickBundle Last = C.Give({Given(Unit(3, "leaver_unit"))});
  for (Peer* P : {&A, &B, &C}) {
    REQUIRE(P->TryTick());
  }
  A.Step.Receive(FromB);
  B.Step.Receive(FromA);

  A.Step.Receive(Last);
  A.Step.Drop(3, 2);
  B.Step.Drop(3, 2);
  CHECK(A.TryTick());
  // B knows C has gone, but tick 1 still waits for C's bundle
  CHECK_FALSE(B.TryTick());
  B.Step.Receive(Last);
  CHECK(B.TryTick());

  CHECK_EQ(HashSimulation(A.World.GetRegistry()),
           HashSimulation(B.World.GetRegistry()));
  CHECK_EQ(A.World.GetRegistry().view<TransformComponent>().size(), 1u);
}

TEST_CASE("Lockstep - dropping itself, a stranger, or the same peer twice "
          "changes nothing more") {
  Peer A(1, {2}, 1), B(2, {1}, 1);
  A.Step.Drop(1, 0);
  A.Step.Drop(9, 0);
  A.Step.Drop(2, 5);
  // the first tick given stands
  A.Step.Drop(2, 1);
  A.Give({});
  REQUIRE(A.TryTick());
  A.Give({});
  CHECK_FALSE(A.TryTick());
  A.Step.Receive(B.Give({}));
  CHECK(A.TryTick());
}

TEST_CASE("FirstPlayerIds - the host's seats come first, and each machine's "
          "follow on from the one before") {
  CHECK(FirstPlayerIds({1, 1}) == std::vector<int>{1, 2});
  CHECK(FirstPlayerIds({3, 1, 2}) == std::vector<int>{1, 4, 5});
  CHECK(FirstPlayerIds({kSeatsPerPeer, kSeatsPerPeer}) ==
        std::vector<int>{1, kSeatsPerPeer + 1});
  // offline: one machine, numbered as it always was
  CHECK(FirstPlayerIds({4}) == std::vector<int>{kOfflineFirstPlayerId});
  CHECK(FirstPlayerIds({}).empty());
}
