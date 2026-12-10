// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <chrono>  // NOLINT(build/c++11)
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>  // NOLINT(build/c++11)
#include <vector>

#include "net/NetSession.h"
#include "input/PlayerNumbering.h"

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

// one machine's end of a lobby: its session, the lobby queue the session
// posts to, and what it has heard there. it answers being asked for its
// seats with Seats, and with Terms for its globe
struct Machine {
  EventBus Bus;
  EventQueue Lobby{&Bus};
  std::unique_ptr<NetSession> Session;
  int Seats = 1;
  MatchSettings Terms;
  std::vector<LobbyStatusEvent> Statuses;
  int AskedForSeats = 0;
  std::optional<MatchSettings> Started;
  std::optional<std::string> Ended;
  std::vector<LobbySeat> Roster;
  int Rosters = 0;
  std::optional<MatchSettings> HostTerms;

  Machine() {
    Bus.Subscribe<LobbyStatusEvent>(
        [this](const LobbyStatusEvent& E) { Statuses.push_back(E); });
    Bus.Subscribe<SeatsWantedEvent>([this](const SeatsWantedEvent&) {
      ++AskedForSeats;
      Session->Outgoing()->Enqueue(SeatsEvent{Seats, Terms});
    });
    Bus.Subscribe<MatchStartedEvent>(
        [this](const MatchStartedEvent& E) { Started = E.Match; });
    Bus.Subscribe<LobbyEndedEvent>(
        [this](const LobbyEndedEvent& E) { Ended = E.Why; });
    Bus.Subscribe<LobbyRosterEvent>([this](const LobbyRosterEvent& E) {
      Roster = E.Seats;
      ++Rosters;
    });
    Bus.Subscribe<LobbyTermsEvent>(
        [this](const LobbyTermsEvent& E) { HostTerms = E.Terms; });
  }

  void Start() { Session->Outgoing()->Enqueue(StartMatchRequestEvent{}); }

  bool HeardStatus(int Joined, int Machines) const {
    return !Statuses.empty() && Statuses.back().Joined == Joined &&
           Statuses.back().Machines == Machines;
  }
};

std::unique_ptr<Machine> Hosting(int Machines) {
  auto Made = std::make_unique<Machine>();
  Made->Session = NetSession::Listen(0, Machines, &Made->Lobby);
  REQUIRE(Made->Session != nullptr);
  return Made;
}

std::unique_ptr<Machine> Joining(const Machine& Host, int Seats = 1) {
  auto Made = std::make_unique<Machine>();
  Made->Seats = Seats;
  Made->Session =
      NetSession::Join("127.0.0.1", Host.Session->Port(), &Made->Lobby);
  REQUIRE(Made->Session != nullptr);
  return Made;
}

// dispatches every machine's lobby queue until Done says so, or patience
// runs out. whether Done was met
bool AwaitLobby(const std::vector<Machine*>& Machines,
                const std::function<bool()>& Done) {
  const auto Deadline = std::chrono::steady_clock::now() + kPatience;
  while (!Done() && std::chrono::steady_clock::now() < Deadline) {
    for (Machine* Each : Machines) {
      Each->Lobby.Dispatch();
    }
    std::this_thread::sleep_for(milliseconds(1));
  }
  return Done();
}

// a host and GuestCount machines, joined and started. Guests[N] is peer N + 1
struct Lobby {
  std::unique_ptr<Machine> Host;
  std::vector<std::unique_ptr<Machine>> Guests;

  explicit Lobby(int GuestCount, int HostSeats = 1,
                 const std::vector<int>& GuestSeats = {}) {
    Host = Hosting(GuestCount + 1);
    Host->Seats = HostSeats;
    Host->Terms.Seed = 77;
    Host->Terms.Subdivisions = 4;
    Host->Terms.Radius = 12.5f;
    std::vector<Machine*> Everyone{Host.get()};
    for (int Guest = 0; Guest < GuestCount; ++Guest) {
      const int Seats =
          Guest < static_cast<int>(GuestSeats.size()) ? GuestSeats[Guest] : 1;
      Guests.push_back(Joining(*Host, Seats));
      Everyone.push_back(Guests.back().get());
    }
    Machine* Starter = Host.get();
    const int All = GuestCount + 1;
    REQUIRE(AwaitLobby(Everyone, [Starter, All]() {
      return Starter->HeardStatus(All, All);
    }));
    Host->Start();
    REQUIRE(AwaitLobby(Everyone, [&Everyone]() {
      return std::all_of(
          Everyone.begin(), Everyone.end(),
          [](const Machine* M) { return M->Started.has_value(); });
    }));
    // whoever got there first is peer 1
    std::sort(Guests.begin(), Guests.end(), [](const auto& A, const auto& B) {
      return A->Started->LocalPeer < B->Started->LocalPeer;
    });
  }

  NetSession* Session(int Peer) {
    return Peer == 0 ? Host->Session.get() : Guests[Peer - 1]->Session.get();
  }
};
}  // namespace

TEST_CASE("NetSession - machines that join are numbered 1 onwards, each is "
          "sent the host's match, and player ids follow on from each "
          "machine's seats") {
  Lobby Match(2, 2, {3, 1});
  const MatchSettings& Host = *Match.Host->Started;
  CHECK_EQ(Host.LocalPeer, 0);
  CHECK_EQ(Host.Peers, 3);
  CHECK_EQ(Host.FirstPlayerId, 1);
  CHECK_EQ(Match.Host->Session->Settings().FirstPlayerId, 1);
  CHECK_EQ(Match.Host->AskedForSeats, 1);

  // the host's 2 seats are players 1 and 2, then peer 1's, then peer 2's
  int Next = 1 + Match.Host->Seats;
  for (int Guest = 0; Guest < 2; ++Guest) {
    const MatchSettings& Theirs = *Match.Guests[Guest]->Started;
    CHECK_EQ(Theirs.LocalPeer, Guest + 1);
    CHECK_EQ(Theirs.Peers, 3);
    CHECK_EQ(Theirs.FirstPlayerId, Next);
    CHECK_EQ(Theirs.Seed, 77u);
    CHECK_EQ(Theirs.Subdivisions, 4u);
    CHECK_EQ(Theirs.Radius, 12.5f);
    CHECK_EQ(Theirs.InputDelay, Host.InputDelay);
    CHECK_EQ(Match.Guests[Guest]->AskedForSeats, 1);
    CHECK_EQ(Match.Session(Guest + 1)->Settings().LocalPeer, Guest + 1);
    Next += Match.Guests[Guest]->Seats;
  }
  CHECK_EQ(Next, 1 + 2 + 3 + 1);
}

TEST_CASE("NetSession - the lobby shows every machine how many are in, and "
          "nobody is asked for seats until the host starts") {
  std::unique_ptr<Machine> Host = Hosting(3);
  std::unique_ptr<Machine> First = Joining(*Host);
  CHECK(AwaitLobby({Host.get(), First.get()}, [&]() {
    return Host->HeardStatus(2, 3) && First->HeardStatus(2, 3);
  }));
  CHECK_EQ(Host->Statuses.front().Joined, 1);
  CHECK_EQ(Host->AskedForSeats, 0);
  CHECK_EQ(First->AskedForSeats, 0);
  CHECK_FALSE(Host->Started.has_value());
}

TEST_CASE("NetSession - a guest leaving before the start is forgotten, and "
          "the match starts without it") {
  std::unique_ptr<Machine> Host = Hosting(3);
  std::unique_ptr<Machine> Leaver = Joining(*Host);
  REQUIRE(AwaitLobby({Host.get()}, [&]() { return Host->HeardStatus(2, 3); }));
  Leaver.reset();
  CHECK(AwaitLobby({Host.get()}, [&]() { return Host->HeardStatus(1, 3); }));

  std::unique_ptr<Machine> A = Joining(*Host);
  std::unique_ptr<Machine> B = Joining(*Host);
  REQUIRE(AwaitLobby({Host.get(), A.get(), B.get()},
                     [&]() { return Host->HeardStatus(3, 3); }));
  Host->Start();
  CHECK(AwaitLobby({Host.get(), A.get(), B.get()}, [&]() {
    return Host->Started && A->Started && B->Started;
  }));
  REQUIRE(A->Started);
  REQUIRE(B->Started);
  CHECK_EQ(A->Started->LocalPeer + B->Started->LocalPeer, 1 + 2);
}

TEST_CASE("NetSession - a machine more than the match is for is turned away") {
  Lobby Match(1);
  std::unique_ptr<Machine> Late = Joining(*Match.Host);
  CHECK(AwaitLobby({Late.get()}, [&]() { return Late->Ended.has_value(); }));
  CHECK_FALSE(Late->Started.has_value());
}

TEST_CASE("NetSession - the host closing the lobby ends it for its guests") {
  std::unique_ptr<Machine> Host = Hosting(3);
  std::unique_ptr<Machine> Guest = Joining(*Host);
  REQUIRE(
      AwaitLobby({Guest.get()}, [&]() { return Guest->HeardStatus(2, 3); }));
  Host.reset();
  CHECK(AwaitLobby({Guest.get()}, [&]() { return Guest->Ended.has_value(); }));
  CHECK_FALSE(Guest->Started.has_value());
}

TEST_CASE("NetSession - a host nobody runs ends the lobby, and a match of "
          "the wrong size isn't hosted") {
  // the port a session listened on, with nobody listening on it any more
  std::unique_ptr<Machine> Gone = Hosting(2);
  const uint16_t Empty = Gone->Session->Port();
  Gone.reset();
  Machine Nobody;
  Nobody.Session =
      NetSession::Join("127.0.0.1", Empty, &Nobody.Lobby, milliseconds(300));
  REQUIRE(Nobody.Session != nullptr);
  CHECK(AwaitLobby({&Nobody}, [&]() { return Nobody.Ended.has_value(); }));

  EventQueue Unused;
  CHECK(NetSession::Listen(0, 1, &Unused) == nullptr);
  CHECK(NetSession::Listen(0, 17, &Unused) == nullptr);
}

TEST_CASE("NetSession - a port can't be listened on twice, and is free again "
          "once the session holding it has gone") {
  std::unique_ptr<Machine> First = Hosting(2);
  const uint16_t Taken = First->Session->Port();
  EventQueue Unused;
  CHECK(NetSession::Listen(Taken, 2, &Unused) == nullptr);

  First.reset();
  std::unique_ptr<NetSession> Again = NetSession::Listen(Taken, 2, &Unused);
  REQUIRE(Again != nullptr);
  CHECK_EQ(Again->Port(), Taken);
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
  NetSession* Sessions[3] = {Match.Session(0), Match.Session(1),
                             Match.Session(2)};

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
  Match.Session(1)->Outgoing()->Enqueue(SendBundleEvent{BundleFrom(5, 3)});
  REQUIRE(AwaitIncoming(Match.Session(0), &Bus,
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

  Match.Guests[0]->Session.reset();
  CHECK(AwaitIncoming(Match.Session(0), &HostBus,
                      [&HostHeard]() { return !HostHeard.empty(); }));
  CHECK(AwaitIncoming(Match.Session(2), &GuestBus,
                      [&GuestHeard]() { return !GuestHeard.empty(); }));
  CHECK(HostHeard == std::vector<int>{1});
  CHECK(GuestHeard == std::vector<int>{1});
}

TEST_CASE("NetSession - the host starts with fewer machines than it takes, "
          "but not with none") {
  std::unique_ptr<Machine> Host = Hosting(4);
  // alone, starting does nothing
  Host->Start();
  std::unique_ptr<Machine> Guest = Joining(*Host);
  REQUIRE(AwaitLobby({Host.get(), Guest.get()},
                     [&]() { return Guest->HeardStatus(2, 4); }));
  CHECK_EQ(Host->AskedForSeats, 0);

  Host->Start();
  REQUIRE(AwaitLobby({Host.get(), Guest.get()},
                     [&]() { return Host->Started && Guest->Started; }));
  CHECK_EQ(Host->Started->Peers, 2);
  CHECK_EQ(Guest->Started->Peers, 2);
}

TEST_CASE("NetSession - a full lobby turns the next machine away") {
  std::unique_ptr<Machine> Host = Hosting(2);
  std::unique_ptr<Machine> Guest = Joining(*Host);
  REQUIRE(AwaitLobby({Host.get(), Guest.get()},
                     [&]() { return Guest->HeardStatus(2, 2); }));
  std::unique_ptr<Machine> Late = Joining(*Host);
  CHECK(AwaitLobby({Late.get()}, [&]() { return Late->Ended.has_value(); }));
}

TEST_CASE("NetSession - every machine is shown every machine's seats, the "
          "host's first, as they change and as machines come and go") {
  std::unique_ptr<Machine> Host = Hosting(3);
  Host->Session->Outgoing()->Enqueue(
      LocalSeatsEvent{{{0, false}, {0, true}}});
  std::unique_ptr<Machine> Guest = Joining(*Host);
  Guest->Session->Outgoing()->Enqueue(
      LocalSeatsEvent{{{0, false}, {0, true}, {0, true}}});
  const std::vector<LobbySeat> Everyone{
      {0, false}, {0, true}, {1, false}, {1, true}, {1, true}};
  CHECK(AwaitLobby({Host.get(), Guest.get()}, [&]() {
    return Host->Roster == Everyone && Guest->Roster == Everyone;
  }));

  // one of the guest's pads leaves
  Guest->Session->Outgoing()->Enqueue(LocalSeatsEvent{{{0, false}}});
  const std::vector<LobbySeat> Fewer{{0, false}, {0, true}, {1, false}};
  CHECK(AwaitLobby({Host.get(), Guest.get()}, [&]() {
    return Host->Roster == Fewer && Guest->Roster == Fewer;
  }));

  // and the guest goes
  Guest.reset();
  const std::vector<LobbySeat> HostOnly{{0, false}, {0, true}};
  CHECK(AwaitLobby({Host.get()}, [&]() { return Host->Roster == HostOnly; }));
}

TEST_CASE("NetSession - a guest is shown the host's globe settings when it "
          "joins and whenever they change, and they are the match's") {
  std::unique_ptr<Machine> Host = Hosting(2);
  MatchSettings Terms;
  Terms.Seed = 12;
  Terms.Subdivisions = 40;
  Terms.Radius = 1.5f;
  Host->Session->Outgoing()->Enqueue(LobbyTermsEvent{Terms});
  std::unique_ptr<Machine> Guest = Joining(*Host);
  REQUIRE(AwaitLobby({Guest.get()}, [&]() {
    return Guest->HostTerms && Guest->HostTerms->Seed == 12u;
  }));
  CHECK_EQ(Guest->HostTerms->Subdivisions, 40u);
  CHECK_EQ(Guest->HostTerms->Radius, 1.5f);

  Terms.Seed = 99;
  Host->Session->Outgoing()->Enqueue(LobbyTermsEvent{Terms});
  CHECK(AwaitLobby({Guest.get()}, [&]() {
    return Guest->HostTerms && Guest->HostTerms->Seed == 99u;
  }));

  // a guest's settings are never anyone's
  MatchSettings Mine;
  Mine.Seed = 5;
  Guest->Session->Outgoing()->Enqueue(LobbyTermsEvent{Mine});
  Host->Terms = Terms;
  Host->Start();
  REQUIRE(AwaitLobby({Host.get(), Guest.get()},
                     [&]() { return Host->Started && Guest->Started; }));
  CHECK_EQ(Guest->Started->Seed, 99u);
}
