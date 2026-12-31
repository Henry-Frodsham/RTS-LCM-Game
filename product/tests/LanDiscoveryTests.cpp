// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <chrono>  // NOLINT(build/c++11)
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <thread>  // NOLINT(build/c++11)
#include <vector>

#include "engine/net/LanBrowser.h"
#include "engine/net/LanDiscovery.h"
#include "engine/net/NetSession.h"

// the codec and the list are pure. the rest are real sockets over the
// loopback address, probing only 127.0.0.1 on a port the host chose freely,
// so they never meet another game on the network or each other. each wait is
// bounded, as in NetSessionTests.cpp

namespace {
using std::chrono::milliseconds;
constexpr milliseconds kPatience{5000};
const char* const kGame = "this game";
using Clock = LanGameList::Clock;

LanReply SomeReply() {
  LanReply Reply;
  Reply.Id = 0xDEADBEEF;
  Reply.Port = 65535;
  Reply.Joined = 2;
  Reply.Machines = 16;
  Reply.Name = "den pc";
  return Reply;
}

bool Await(const std::function<void()>& Pump,
           const std::function<bool()>& Done) {
  const auto Deadline = Clock::now() + kPatience;
  while (!Done() && Clock::now() < Deadline) {
    Pump();
    std::this_thread::sleep_for(milliseconds(1));
  }
  return Done();
}

// what a browser has posted
struct Listing {
  EventBus Bus;
  EventQueue Queue{&Bus};
  std::vector<LanGame> Games;
  int Posts = 0;
  Listing() {
    Bus.Subscribe<LanGamesEvent>([this](const LanGamesEvent& Event) {
      Games = Event.Games;
      ++Posts;
    });
  }
};
}  // namespace

TEST_CASE("LanDiscovery - a probe is recognised, and nothing else is") {
  const std::vector<uint8_t> Probe = EncodeLanProbe(kGame);
  CHECK(IsLanProbe(Probe, kGame));
  CHECK_FALSE(IsLanProbe({}, kGame));
  CHECK_FALSE(IsLanProbe(EncodeLanReply(SomeReply()), kGame));

  // another game's, whose name starts or continues this one's included
  for (const char* Other : {"", "this", "this game 2", "that game"}) {
    CHECK_FALSE(IsLanProbe(EncodeLanProbe(Other), kGame));
  }

  std::vector<uint8_t> Longer = Probe;
  Longer.push_back(0);
  CHECK_FALSE(IsLanProbe(Longer, kGame));
  for (size_t Byte = 0; Byte < Probe.size(); ++Byte) {
    std::vector<uint8_t> Changed = Probe;
    Changed[Byte] ^= 0xFF;
    CHECK_FALSE(IsLanProbe(Changed, kGame));
  }
}

TEST_CASE("LanDiscovery - a reply comes back as it was sent") {
  const LanReply Sent = SomeReply();
  const std::optional<LanReply> Back = DecodeLanReply(EncodeLanReply(Sent));
  REQUIRE(Back.has_value());
  CHECK_EQ(Back->Id, Sent.Id);
  CHECK_EQ(Back->Port, Sent.Port);
  CHECK_EQ(Back->Joined, Sent.Joined);
  CHECK_EQ(Back->Machines, Sent.Machines);
  CHECK_EQ(Back->Name, Sent.Name);

  LanReply Nameless;
  const std::optional<LanReply> Empty =
      DecodeLanReply(EncodeLanReply(Nameless));
  REQUIRE(Empty.has_value());
  CHECK(Empty->Name.empty());
  CHECK_EQ(Empty->Id, 0);
}

TEST_CASE("LanDiscovery - a long name is cut to the limit, never mid "
          "character") {
  LanReply Long = SomeReply();
  Long.Name = std::string(kLanNameMax + 10, 'a');
  CHECK_EQ(DecodeLanReply(EncodeLanReply(Long))->Name,
           std::string(kLanNameMax, 'a'));

  // a two byte character straddling the limit is left out whole
  Long.Name = std::string(kLanNameMax - 1, 'a') + "\xC3\xA9";
  CHECK_EQ(DecodeLanReply(EncodeLanReply(Long))->Name,
           std::string(kLanNameMax - 1, 'a'));

  // one that ends exactly on it is kept
  Long.Name = std::string(kLanNameMax - 2, 'a') + "\xC3\xA9";
  CHECK_EQ(DecodeLanReply(EncodeLanReply(Long))->Name, Long.Name);
}

TEST_CASE("LanDiscovery - a reply cut short, padded, or from another build "
          "or program decodes to nothing") {
  const std::vector<uint8_t> Good = EncodeLanReply(SomeReply());
  CHECK_FALSE(DecodeLanReply({}).has_value());
  CHECK_FALSE(DecodeLanReply(EncodeLanProbe(kGame)).has_value());
  for (size_t Length = 0; Length < Good.size(); ++Length) {
    CHECK_FALSE(DecodeLanReply(std::vector<uint8_t>(
                                   Good.begin(), Good.begin() + Length))
                    .has_value());
  }
  std::vector<uint8_t> Padded = Good;
  Padded.push_back('x');
  CHECK_FALSE(DecodeLanReply(Padded).has_value());

  // the magic's 4 bytes, then the protocol
  std::vector<uint8_t> OtherBuild = Good;
  OtherBuild[4] = kLanProtocol + 1;
  CHECK_FALSE(DecodeLanReply(OtherBuild).has_value());
  std::vector<uint8_t> OtherProgram = Good;
  OtherProgram[0] ^= 0xFF;
  CHECK_FALSE(DecodeLanReply(OtherProgram).has_value());

  // a name length past the limit, with that many bytes after it
  LanReply Named = SomeReply();
  Named.Name.clear();
  std::vector<uint8_t> TooLong = EncodeLanReply(Named);
  TooLong.back() = static_cast<uint8_t>(kLanNameMax + 1);
  TooLong.resize(TooLong.size() + kLanNameMax + 1, 'a');
  CHECK_FALSE(DecodeLanReply(TooLong).has_value());
}

TEST_CASE("LanDiscovery - a host is listed by name, or by address without "
          "one, and a full one says so") {
  LanGame Game{SomeReply(), "192.168.1.20"};
  CHECK_EQ(LanGameLine(Game), "den pc   2 of 16 machines");
  Game.Host.Name.clear();
  CHECK_EQ(LanGameLine(Game), "192.168.1.20   2 of 16 machines");
  Game.Host.Joined = 16;
  CHECK_EQ(LanGameLine(Game), "192.168.1.20   full");
}

TEST_CASE("LanGameList - hosts are listed in the order first heard, and "
          "only a change is news") {
  LanGameList List(milliseconds(1000));
  const Clock::time_point Start{};
  LanReply First = SomeReply();
  LanReply Second = SomeReply();
  Second.Id = 7;

  CHECK(List.Heard(First, "10.0.0.1", Start));
  CHECK(List.Heard(Second, "10.0.0.2", Start));
  CHECK_FALSE(List.Heard(First, "10.0.0.1", Start + milliseconds(10)));
  REQUIRE_EQ(List.Games().size(), 2);
  CHECK_EQ(List.Games()[0].Host.Id, First.Id);
  CHECK_EQ(List.Games()[1].Host.Id, Second.Id);

  First.Joined = 3;
  CHECK(List.Heard(First, "10.0.0.1", Start));
  CHECK_EQ(List.Games()[0].Host.Joined, 3);
  First.Name = "renamed";
  CHECK(List.Heard(First, "10.0.0.1", Start));
  CHECK_EQ(List.Games()[0].Host.Name, "renamed");
}

TEST_CASE("LanGameList - a host heard from a second address keeps its "
          "first") {
  LanGameList List(milliseconds(1000));
  CHECK(List.Heard(SomeReply(), "192.168.1.20", Clock::time_point{}));
  CHECK_FALSE(
      List.Heard(SomeReply(), "127.0.0.1", Clock::time_point{}));
  REQUIRE_EQ(List.Games().size(), 1);
  CHECK_EQ(List.Games()[0].Address, "192.168.1.20");
}

TEST_CASE("LanGameList - a host is forgotten once unheard for longer than "
          "the patience, and not before") {
  LanGameList List(milliseconds(1000));
  const Clock::time_point Start{};
  LanReply Quiet = SomeReply();
  LanReply Chatty = SomeReply();
  Chatty.Id = 9;
  List.Heard(Quiet, "10.0.0.1", Start);
  List.Heard(Chatty, "10.0.0.2", Start);

  CHECK_FALSE(List.Forget(Start + milliseconds(1000)));
  CHECK_EQ(List.Games().size(), 2);
  List.Heard(Chatty, "10.0.0.2", Start + milliseconds(900));
  CHECK(List.Forget(Start + milliseconds(1001)));
  REQUIRE_EQ(List.Games().size(), 1);
  CHECK_EQ(List.Games()[0].Host.Id, Chatty.Id);
  CHECK_FALSE(List.Forget(Start + milliseconds(1900)));
  CHECK(List.Forget(Start + milliseconds(1901)));
  CHECK(List.Games().empty());
  CHECK_FALSE(List.Forget(Start + milliseconds(5000)));
}

TEST_CASE("LanDiscovery - a host is advertised only when asked to be") {
  EventBus Bus;
  EventQueue Lobby(&Bus);
  std::unique_ptr<NetSession> Quiet = NetSession::Listen(0, 2, &Lobby);
  REQUIRE_NE(Quiet, nullptr);
  CHECK_EQ(Quiet->DiscoveryPort(), 0);

  std::unique_ptr<NetSession> Advertised =
      NetSession::Listen(0, 2, &Lobby, LanAdvert{kGame, "named", 0});
  REQUIRE_NE(Advertised, nullptr);
  CHECK_NE(Advertised->DiscoveryPort(), 0);
}

TEST_CASE("LanDiscovery - a host answers its own game's probe, and nothing "
          "else") {
  EventBus Bus;
  EventQueue Lobby(&Bus);
  std::unique_ptr<NetSession> Host =
      NetSession::Listen(0, 3, &Lobby, LanAdvert{kGame, "den pc", 0});
  REQUIRE_NE(Host, nullptr);
  // the host has started ENet, which the socket needs
  std::unique_ptr<LanSocket> Asker = LanSocket::Open(0, false);
  REQUIRE_NE(Asker, nullptr);

  CHECK(Asker->Send("127.0.0.1", Host->DiscoveryPort(), {'h', 'i'}));
  CHECK(Asker->Send("127.0.0.1", Host->DiscoveryPort(),
                    EncodeLanProbe("another game")));
  CHECK(Asker->Send("127.0.0.1", Host->DiscoveryPort(), EncodeLanProbe(kGame)));
  std::vector<LanReply> Replies;
  REQUIRE(Await(
      [&]() {
        Asker->Wait(milliseconds(10));
        while (auto Got = Asker->Receive()) {
          if (auto Reply = DecodeLanReply(Got->Bytes)) {
            Replies.push_back(*Reply);
          }
        }
      },
      [&]() { return !Replies.empty(); }));
  // the rest was sent first, so had any been answered that would be in by now
  std::this_thread::sleep_for(milliseconds(50));
  int Extra = 0;
  while (auto Got = Asker->Receive()) {
    ++Extra;
  }
  CHECK_EQ(Extra, 0);
  REQUIRE_EQ(Replies.size(), 1);
  CHECK_EQ(Replies[0].Name, "den pc");
  CHECK_EQ(Replies[0].Port, Host->Port());
  CHECK_EQ(Replies[0].Joined, 1);
  CHECK_EQ(Replies[0].Machines, 3);
}

TEST_CASE("LanBrowser - finds a host, and hears when a machine joins it") {
  EventBus HostBus;
  EventQueue HostLobby(&HostBus);
  std::unique_ptr<NetSession> Host =
      NetSession::Listen(0, 4, &HostLobby, LanAdvert{kGame, "den pc", 0});
  REQUIRE_NE(Host, nullptr);

  Listing Found;
  std::unique_ptr<LanBrowser> Browser = LanBrowser::Start(
      &Found.Queue, kGame, Host->DiscoveryPort(), {"127.0.0.1"});
  REQUIRE_NE(Browser, nullptr);
  const auto Pump = [&]() {
    Found.Queue.Dispatch();
    HostLobby.Dispatch();
  };
  REQUIRE(Await(Pump, [&]() { return Found.Games.size() == 1; }));
  CHECK_EQ(Found.Games[0].Address, "127.0.0.1");
  CHECK_EQ(Found.Games[0].Host.Name, "den pc");
  CHECK_EQ(Found.Games[0].Host.Port, Host->Port());
  CHECK_EQ(Found.Games[0].Host.Joined, 1);
  CHECK_EQ(Found.Games[0].Host.Machines, 4);

  // joined at the address and port the browser found
  EventBus GuestBus;
  EventQueue GuestLobby(&GuestBus);
  std::unique_ptr<NetSession> Guest = NetSession::Join(
      Found.Games[0].Address, Found.Games[0].Host.Port, &GuestLobby);
  REQUIRE_NE(Guest, nullptr);
  CHECK(Await(
      [&]() {
        Pump();
        GuestLobby.Dispatch();
      },
      [&]() {
        return Found.Games.size() == 1 && Found.Games[0].Host.Joined == 2;
      }));
}

TEST_CASE("LanBrowser - with nobody hosting, it posts nothing") {
  Listing Found;
  // a port nothing is bound to: open one, note it, and close it again
  EventBus Bus;
  EventQueue Lobby(&Bus);
  std::unique_ptr<NetSession> Gone =
      NetSession::Listen(0, 2, &Lobby, LanAdvert{kGame, "", 0});
  REQUIRE_NE(Gone, nullptr);
  const uint16_t Port = Gone->DiscoveryPort();
  Gone.reset();

  std::unique_ptr<LanBrowser> Browser =
      LanBrowser::Start(&Found.Queue, kGame, Port, {"127.0.0.1"});
  REQUIRE_NE(Browser, nullptr);
  std::this_thread::sleep_for(milliseconds(200));
  Found.Queue.Dispatch();
  CHECK_EQ(Found.Posts, 0);
}
