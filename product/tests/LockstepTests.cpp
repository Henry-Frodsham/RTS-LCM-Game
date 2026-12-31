// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <optional>
#include <set>
#include <utility>
#include <vector>

#include "engine/input/PlayerNumbering.h"
#include "engine/net/Lockstep.h"

// lockstep runs every peer's simulation from the same commands: each peer's
// own are put off by the input delay and sent to the rest, and no tick runs
// until every peer's bundle for it is in. these pass bundles between peers
// in memory, in whatever order a test needs. what the commands do is the
// game's (NetMatchTests.cpp): here they are bytes, and a simulation is
// everything applied to it

namespace {
using Commands = std::vector<uint8_t>;

// one machine in the game: its simulation and its lockstep
struct Peer {
  std::vector<uint8_t> Applied;
  Lockstep Step;
  uint64_t Now = 0;
  std::optional<uint64_t> LastHash;

  Peer(int Id, std::set<int> Others, uint64_t Delay)
      : Step(Id, std::move(Others), Delay) {}

  uint64_t Hash() const {
    uint64_t Sum = Now;
    for (const uint8_t Byte : Applied) Sum = Sum * 31 + Byte;
    return Sum;
  }

  // what this peer gives on its current tick, for sending
  TickBundle Give(Commands Given = {}) {
    return Step.Schedule(Now, std::move(Given), LastHash);
  }

  // runs the current tick if every bundle for it is in
  bool TryTick() {
    if (!Step.Ready(Now)) return false;
    for (const TickBundle& Bundle : Step.Take(Now)) {
      Applied.insert(Applied.end(), Bundle.Commands.begin(),
                     Bundle.Commands.end());
    }
    LastHash = Hash();
    ++Now;
    return true;
  }
};

// both peers give their commands for the tick, swap bundles and run it
void Lockstep2(Peer* A, Peer* B, Commands FromA = {}, Commands FromB = {}) {
  const TickBundle ToB = A->Give(std::move(FromA));
  const TickBundle ToA = B->Give(std::move(FromB));
  A->Step.Receive(ToA);
  B->Step.Receive(ToB);
  REQUIRE(A->TryTick());
  REQUIRE(B->TryTick());
}
}  // namespace

TEST_CASE("Lockstep - a command is applied on every peer, input delay ticks "
          "after it was given") {
  Peer A(1, {2}, 2), B(2, {1}, 2);
  Lockstep2(&A, &B, {10}, {20});
  // given on tick 0, so nothing yet
  CHECK(A.Applied.empty());
  Lockstep2(&A, &B);
  CHECK(A.Applied.empty());
  // tick 2: both commands, on both peers
  Lockstep2(&A, &B);
  CHECK(A.Applied == Commands{10, 20});
  CHECK(B.Applied == Commands{10, 20});
}

TEST_CASE("Lockstep - no tick runs without every peer's bundle, and a late "
          "one lets it run") {
  Peer A(1, {2}, 1), B(2, {1}, 1);
  // tick 0 needs no bundles: nothing could have been given for it
  A.Give();
  CHECK(A.TryTick());
  // tick 1 waits for B's bundle
  A.Give();
  CHECK_FALSE(A.TryTick());
  CHECK_FALSE(A.TryTick());
  A.Step.Receive(B.Give());
  CHECK(A.TryTick());
  CHECK_EQ(A.Now, 2u);
}

TEST_CASE("Lockstep - a tick's bundles are taken in peer order, whatever "
          "order they came in, once") {
  Lockstep Step(2, {1, 3}, 1);
  TickBundle Third, First;
  Third.Tick = First.Tick = 1;
  Third.Peer = 3;
  Third.Commands = {30, 31};
  First.Peer = 1;
  First.Commands = {10};
  Step.Receive(Third);
  Step.Schedule(0, {20}, std::nullopt);
  Step.Receive(First);
  REQUIRE(Step.Ready(1));
  const std::vector<TickBundle> Taken = Step.Take(1);
  REQUIRE_EQ(Taken.size(), 3u);
  for (int Index = 0; Index < 3; ++Index) {
    CHECK_EQ(Taken[Index].Peer, Index + 1);
    CHECK_EQ(Taken[Index].Tick, 1u);
  }
  CHECK(Taken[0].Commands == Commands{10});
  CHECK(Taken[1].Commands == Commands{20});
  CHECK(Taken[2].Commands == Commands{30, 31});
  CHECK(Step.Take(1).empty());
}

TEST_CASE("Lockstep - a peer whose simulation drifts is found out by the "
          "hashes, at the tick it drifted") {
  Peer A(1, {2}, 2), B(2, {1}, 2);
  Lockstep2(&A, &B, {1}, {2});
  for (int Tick = 0; Tick < 5; ++Tick) Lockstep2(&A, &B);
  CHECK_FALSE(A.Step.DesyncedAt().has_value());
  CHECK_FALSE(B.Step.DesyncedAt().has_value());

  // something outside the commands changes A only
  A.Applied.push_back(99);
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
  Stranger.Commands = {1};
  A.Step.Receive(Stranger);
  TickBundle Old;
  Old.Tick = 1;
  Old.Peer = 2;
  Old.Commands = {2};
  A.Step.Receive(Old);
  TickBundle Self;
  Self.Tick = 2;
  Self.Peer = 1;
  Self.Commands = {3};
  A.Step.Receive(Self);

  // ticks 2 and 3 run on the bundles that were real, and nothing dropped is
  // in them
  Lockstep2(&A, &B);
  Lockstep2(&A, &B);
  CHECK(A.Applied.empty());
}

TEST_CASE("Lockstep - a peer that leaves is waited for up to the tick the "
          "host chose, and not from it") {
  Peer A(1, {2}, 1), B(2, {1}, 1);
  A.Give();
  REQUIRE(A.TryTick());
  // the host relayed B's bundles up to tick 1, so B counts until tick 2
  A.Step.Drop(2, 2);

  A.Give();
  CHECK_FALSE(A.TryTick());
  A.Step.Receive(B.Give());
  CHECK(A.TryTick());

  A.Give();
  CHECK(A.TryTick());
  CHECK_EQ(A.Now, 3u);
}

// the leaver's last bundle reaches one peer before the news and the other
// after it. dropping at the host's tick, both still apply it
TEST_CASE("Lockstep - peers that hear of a leave at different times apply "
          "the same commands") {
  Peer A(1, {2, 3}, 1), B(2, {1, 3}, 1), C(3, {1, 2}, 1);
  // everyone's bundles for tick 1, C's the last it sends
  const TickBundle FromA = A.Give();
  const TickBundle FromB = B.Give();
  const TickBundle Last = C.Give({30});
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

  CHECK(A.Applied == Commands{30});
  CHECK(B.Applied == Commands{30});
}

TEST_CASE("Lockstep - dropping itself, a stranger, or the same peer twice "
          "changes nothing more") {
  Peer A(1, {2}, 1), B(2, {1}, 1);
  A.Step.Drop(1, 0);
  A.Step.Drop(9, 0);
  A.Step.Drop(2, 5);
  // the first tick given stands
  A.Step.Drop(2, 1);
  A.Give();
  REQUIRE(A.TryTick());
  A.Give();
  CHECK_FALSE(A.TryTick());
  A.Step.Receive(B.Give());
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
