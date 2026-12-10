// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <memory>
#include <vector>

#include "net/CommandCodec.h"
#include "DetachedRenderQueue.h"
#include "net/NetMatch.h"
#include "net/NetSession.h"
#include "input/PlayerNumbering.h"
#include "sim/StateHash.h"
#include "TestGlobe.h"
#include "sim/TransformComponent.h"

// two machines' matches wired together in memory, the way NetSession wires
// them over the network: what one sends arrives on the other's Incoming. the
// test decides when it is delivered, so a late machine can be played out

namespace {
// one machine: its simulation, its match, and the queues a session would own
struct Machine {
  DetachedRenderQueue NoRenderer;
  WorldManager World{NoRenderer.Links()};
  EventBus SentBus;
  EventQueue Sent{&SentBus};
  EventQueue Incoming;
  NetMatch Match;

  explicit Machine(int Peer, int Peers = 2)
      : Match(Terms(Peer, Peers), &Incoming, &Sent) {}

  static MatchSettings Terms(int Peer, int Peers) {
    MatchSettings Terms;
    Terms.LocalPeer = Peer;
    Terms.Peers = Peers;
    Terms.InputDelay = 2;
    return Terms;
  }
  void GiveGlobe() {
    World.CompFactory->LinkInbox->Enqueue(GlobeBuiltEvent(&TestGlobe()));
  }
  size_t Units() const {
    return World.GetRegistry().view<TransformComponent>().size();
  }
};

// delivers everything From has sent to To, through the codec as the
// network would
void Deliver(Machine* From, Machine* To) {
  EventBus Relay;
  Relay.Subscribe<SendBundleEvent>([To](const SendBundleEvent& Event) {
    std::vector<uint8_t> Bytes;
    CommandCodec::EncodeBundle(Event.Bundle, &Bytes);
    size_t Offset = 0;
    To->Incoming.Enqueue(*CommandCodec::DecodeBundle(Bytes, &Offset));
  });
  From->Sent.Dispatch(Relay);
}

// each runs a tick, then they swap what they sent, until both have run Ticks
// match ticks
void RunBoth(Machine* A, Machine* B, int Ticks) {
  const uint64_t Target = A->Match.TicksRun() + Ticks;
  for (int Guard = 0; Guard < Ticks * 4 && (A->Match.TicksRun() < Target ||
                                            B->Match.TicksRun() < Target);
       ++Guard) {
    if (A->Match.TicksRun() < Target) A->Match.TryStep(&A->World);
    if (B->Match.TicksRun() < Target) B->Match.TryStep(&B->World);
    Deliver(A, B);
    Deliver(B, A);
  }
  REQUIRE_EQ(A->Match.TicksRun(), Target);
  REQUIRE_EQ(B->Match.TicksRun(), Target);
}

// both get their globes and take the step that delivers them, so the match
// starts on the next
void Start(Machine* A, Machine* B) {
  for (Machine* M : {A, B}) {
    M->GiveGlobe();
    REQUIRE(M->Match.TryStep(&M->World));
    REQUIRE_EQ(M->Match.TicksRun(), 0u);
  }
}

SpawnUnitCommand Unit(int Player, const char* Name) {
  return SpawnUnitCommand(Name, "unit.gltf", Name, Vec3(0.5f, 0.f, -5.f),
                          Vec3(0.f, 1.f, 0.f), {BiomeType::Plains}, 100.f,
                          10.f, 5.f, Player, 3.f);
}
}  // namespace

TEST_CASE("NetMatch - until its globe arrives the simulation steps on its "
          "own, and the match hasn't started") {
  Machine A(0);
  CHECK(A.Match.TryStep(&A.World));
  CHECK(A.Match.TryStep(&A.World));
  CHECK_EQ(A.Match.TicksRun(), 0u);
  // nothing sent: the other machine has nothing to wait on yet
  EventBus Count;
  int Sent = 0;
  Count.Subscribe<SendBundleEvent>([&Sent](const SendBundleEvent&) { ++Sent; });
  A.Sent.Dispatch(Count);
  CHECK_EQ(Sent, 0);
}

TEST_CASE("NetMatch - a machine waits for the other's bundle, and runs once "
          "it comes") {
  Machine A(0), B(1);
  A.GiveGlobe();
  B.GiveGlobe();
  // the step that delivers the globe, then the delay's free ticks
  REQUIRE(A.Match.TryStep(&A.World));
  for (int Tick = 0; Tick < 2; ++Tick) CHECK(A.Match.TryStep(&A.World));
  CHECK_EQ(A.Match.TicksRun(), 2u);
  // tick 2 needs B's bundle, which hasn't come
  CHECK_FALSE(A.Match.TryStep(&A.World));
  CHECK_FALSE(A.Match.TryStep(&A.World));
  CHECK_EQ(A.Match.TicksRun(), 2u);

  // B catches up, and its bundles reach A
  B.Match.TryStep(&B.World);
  for (int Tick = 0; Tick < 3; ++Tick) B.Match.TryStep(&B.World);
  Deliver(&B, &A);
  CHECK(A.Match.TryStep(&A.World));
  CHECK_EQ(A.Match.TicksRun(), 3u);
}

TEST_CASE("NetMatch - a command given on one machine is applied on both, and "
          "they stay the same state for state") {
  Machine A(0), B(1);
  Start(&A, &B);
  A.World.CompFactory->CommandQueue->Enqueue(Unit(1, "host_unit"));
  RunBoth(&A, &B, 1);
  B.World.CompFactory->CommandQueue->Enqueue(Unit(kSeatsPerPeer + 1, "guest"));
  RunBoth(&A, &B, 30);

  CHECK_EQ(A.Units(), 2u);
  CHECK_EQ(B.Units(), 2u);
  CHECK_EQ(HashSimulation(A.World.GetRegistry()),
           HashSimulation(B.World.GetRegistry()));
  CHECK_FALSE(A.Match.State().DesyncedAt().has_value());
  CHECK_FALSE(B.Match.State().DesyncedAt().has_value());
}

TEST_CASE("NetMatch - when the other machine leaves, the game goes on "
          "without waiting for it") {
  Machine A(0), B(1);
  Start(&A, &B);
  RunBoth(&A, &B, 4);
  // B's bundles reach as far as tick 5, so the host drops it from tick 6
  CHECK(A.Match.TryStep(&A.World));
  CHECK(A.Match.TryStep(&A.World));
  CHECK_FALSE(A.Match.TryStep(&A.World));
  A.Incoming.Enqueue(PeerLeftEvent{1, 6});
  CHECK(A.Match.TryStep(&A.World));
  CHECK(A.Match.TryStep(&A.World));
  CHECK_EQ(A.Match.TicksRun(), 8u);
}

TEST_CASE("NetMatch - when the host leaves, the match ends and nothing more "
          "runs") {
  Machine A(0), B(1);
  Start(&A, &B);
  RunBoth(&A, &B, 3);
  const uint64_t Before = B.Match.TicksRun();

  B.Incoming.Enqueue(PeerLeftEvent{0, 0});
  CHECK_FALSE(B.Match.TryStep(&B.World));
  CHECK(B.Match.Ended());
  // still over when the host's last bundles turn up after
  Deliver(&A, &B);
  CHECK_FALSE(B.Match.TryStep(&B.World));
  CHECK_EQ(B.Match.TicksRun(), Before);
  CHECK_FALSE(A.Match.Ended());
}

TEST_CASE("NetMatch - a machine leaving isn't the end of the match") {
  Machine A(0), B(1);
  Start(&A, &B);
  A.Incoming.Enqueue(PeerLeftEvent{1, 0});
  CHECK(A.Match.TryStep(&A.World));
  CHECK_FALSE(A.Match.Ended());
}
