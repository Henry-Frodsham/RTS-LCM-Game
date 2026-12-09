// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>  // NOLINT(build/c++11)
#include <functional>
#include <future>  // NOLINT(build/c++11)
#include <memory>
#include <optional>
#include <thread>  // NOLINT(build/c++11)
#include <vector>

#include "NetSession.h"
#include "PlayerNumbering.h"

// real ENet sessions over the loopback address, in one process. the host
// listens on whatever port is free, so these never clash with anything else
// running. each wait is bounded: on a working loopback every message arrives
// in milliseconds, so the bounds only matter when something is broken

namespace {
using std::chrono::milliseconds;
constexpr milliseconds kPatience{5000};

// dispatches Session's incoming queue until Done says so, or patience runs
// out. whether Done was met
bool AwaitIncoming(NetSession* Session, EventBus* Bus,
                   const std::function<bool()>& Done) {
  const auto Deadline = std::chrono::steady_clock::now() + kPatience;
  while (!Done() && std::chrono::steady_clock::now() < Deadline) {
    Session->Incoming()->Dispatch(*Bus);
    std::this_thread::sleep_for(milliseconds(1));
  }
  return Done();
}

TickBundle BundleFrom(int Peer, uint64_t Tick) {
  TickBundle Bundle;
  Bundle.Tick = Tick;
  Bundle.Peer = Peer;
  Bundle.HasHash = true;
  Bundle.HashedTick = Tick - 4;
  Bundle.Hash = 0xABCDEF0123456789ull;
  Bundle.Commands.push_back(
      QueuedCommand{Tick, Peer * kSeatsPerPeer + 1, 0,
                    ClearSelectionCommand(Peer * kSeatsPerPeer + 1)});
  return Bundle;
}

// a host and Guests machines joined to it
struct Lobby {
  std::unique_ptr<NetSession> Host;
  std::vector<std::unique_ptr<NetSession>> Guests;

  explicit Lobby(int Guests) {
    Host = NetSession::Listen(0);
    REQUIRE(Host != nullptr);
    MatchSettings Terms;
    Terms.Peers = Guests + 1;
    Terms.Seed = 77;
    Terms.Subdivisions = 4;
    Terms.Radius = 12.5f;
    // the host waits on another thread while the guests join on this one
    auto Waited = std::async(std::launch::async, [this, Terms]() {
      return Host->WaitForPlayers(Terms, kPatience);
    });
    // and each guest waits for the match to start, so they join at once, as
    // separate machines would
    const uint16_t Port = Host->Port();
    std::vector<std::future<std::unique_ptr<NetSession>>> Joining;
    for (int Guest = 0; Guest < Guests; ++Guest) {
      Joining.push_back(std::async(std::launch::async, [Port]() {
        return NetSession::Join("127.0.0.1", Port, kPatience);
      }));
    }
    for (auto& Joined : Joining) {
      this->Guests.push_back(Joined.get());
      REQUIRE(this->Guests.back() != nullptr);
    }
    REQUIRE(Waited.get());
    // whoever got there first is peer 1: Guests[N] is peer N + 1 from here
    std::sort(this->Guests.begin(), this->Guests.end(),
              [](const auto& A, const auto& B) {
                return A->Settings().LocalPeer < B->Settings().LocalPeer;
              });
  }
};
}  // namespace

TEST_CASE("NetSession - machines that join are numbered 1 onwards, and "
          "each is sent the host's match") {
  Lobby Match(2);
  CHECK_EQ(Match.Host->Settings().LocalPeer, 0);
  for (int Guest = 0; Guest < 2; ++Guest) {
    const MatchSettings& Theirs = Match.Guests[Guest]->Settings();
    CHECK_EQ(Theirs.LocalPeer, Guest + 1);
    CHECK_EQ(Theirs.Peers, 3);
    CHECK_EQ(Theirs.Seed, 77u);
    CHECK_EQ(Theirs.Subdivisions, 4u);
    CHECK_EQ(Theirs.Radius, 12.5f);
    CHECK_EQ(Theirs.InputDelay, Match.Host->Settings().InputDelay);
  }
}

TEST_CASE("NetSession - a bundle reaches every other machine, passed on by "
          "the host, and comes back as it was sent") {
  Lobby Match(2);
  std::vector<std::vector<TickBundle>> Got(3);
  std::vector<std::unique_ptr<EventBus>> Buses;
  for (int Machine = 0; Machine < 3; ++Machine) {
    Buses.push_back(std::make_unique<EventBus>());
    Buses.back()->Subscribe<TickBundle>(
        [&Got, Machine](const TickBundle& Bundle) {
          Got[Machine].push_back(Bundle);
        });
  }
  NetSession* Sessions[3] = {Match.Host.get(), Match.Guests[0].get(),
                             Match.Guests[1].get()};

  // guest 1 sends, and the host and guest 2 receive
  Sessions[1]->Outgoing()->Enqueue(SendBundleEvent{BundleFrom(1, 10)});
  CHECK(AwaitIncoming(Sessions[0], Buses[0].get(),
                      [&Got]() { return Got[0].size() == 1; }));
  CHECK(AwaitIncoming(Sessions[2], Buses[2].get(),
                      [&Got]() { return Got[2].size() == 1; }));
  for (int Machine : {0, 2}) {
    REQUIRE_EQ(Got[Machine].size(), 1u);
    const TickBundle& Bundle = Got[Machine][0];
    CHECK_EQ(Bundle.Tick, 10u);
    CHECK_EQ(Bundle.Peer, 1);
    CHECK_EQ(Bundle.Hash, 0xABCDEF0123456789ull);
    REQUIRE_EQ(Bundle.Commands.size(), 1u);
    CHECK_EQ(Bundle.Commands[0].PlayerId, kSeatsPerPeer + 1);
  }

  // the host's own reaches both guests
  Sessions[0]->Outgoing()->Enqueue(SendBundleEvent{BundleFrom(0, 11)});
  CHECK(AwaitIncoming(Sessions[1], Buses[1].get(),
                      [&Got]() { return Got[1].size() == 1; }));
  CHECK(AwaitIncoming(Sessions[2], Buses[2].get(),
                      [&Got]() { return Got[2].size() == 2; }));
  // and nobody hears their own
  Sessions[0]->Incoming()->Dispatch(*Buses[0]);
  CHECK_EQ(Got[0].size(), 1u);
}

TEST_CASE("NetSession - a guest claiming to be someone else is taken for "
          "who it is") {
  Lobby Match(1);
  std::optional<TickBundle> Got;
  EventBus Bus;
  Bus.Subscribe<TickBundle>([&Got](const TickBundle& B) { Got = B; });
  Match.Guests[0]->Outgoing()->Enqueue(SendBundleEvent{BundleFrom(5, 3)});
  REQUIRE(AwaitIncoming(Match.Host.get(), &Bus,
                        [&Got]() { return Got.has_value(); }));
  CHECK_EQ(Got->Peer, 1);
}

TEST_CASE("NetSession - a machine leaving is heard by the rest") {
  Lobby Match(2);
  std::vector<int> HostHeard, GuestHeard;
  EventBus HostBus, GuestBus;
  HostBus.Subscribe<PeerLeftEvent>(
      [&HostHeard](const PeerLeftEvent& E) { HostHeard.push_back(E.Peer); });
  GuestBus.Subscribe<PeerLeftEvent>(
      [&GuestHeard](const PeerLeftEvent& E) { GuestHeard.push_back(E.Peer); });

  Match.Guests[0].reset();
  CHECK(AwaitIncoming(Match.Host.get(), &HostBus,
                      [&HostHeard]() { return !HostHeard.empty(); }));
  CHECK(AwaitIncoming(Match.Guests[1].get(), &GuestBus,
                      [&GuestHeard]() { return !GuestHeard.empty(); }));
  CHECK(HostHeard == std::vector<int>{1});
  CHECK(GuestHeard == std::vector<int>{1});
}

TEST_CASE("NetSession - a match nobody joins, and a host nobody runs, give "
          "up when their time is up") {
  std::unique_ptr<NetSession> Host = NetSession::Listen(0);
  REQUIRE(Host != nullptr);
  MatchSettings Terms;
  Terms.Peers = 2;
  CHECK_FALSE(Host->WaitForPlayers(Terms, milliseconds(100)));

  // the port a session listened on, with nobody listening on it any more
  const uint16_t Empty = Host->Port();
  Host.reset();
  CHECK(NetSession::Join("127.0.0.1", Empty, milliseconds(300)) == nullptr);

  std::unique_ptr<NetSession> TooBig = NetSession::Listen(0);
  REQUIRE(TooBig != nullptr);
  Terms.Peers = 17;
  CHECK_FALSE(TooBig->WaitForPlayers(Terms, milliseconds(100)));
}
