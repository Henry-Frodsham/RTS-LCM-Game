// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <chrono>  // NOLINT(build/c++11)
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

// finding the matches hosted on this network. a browser (LanBrowser.h) sends a
// probe naming its game to the discovery port, by broadcast and to this
// machine, and every host of that game waiting there for machines replies to it
// with a LanReply. broadcasts stay on the local network: a host anywhere else
// is joined by its address

inline constexpr uint16_t kDefaultDiscoveryPort = 7778;
// the longest name a host is listed under, in bytes
inline constexpr size_t kLanNameMax = 32;
// bump whenever the lobby or match messages change, so a build is never
// shown a host it can't play with
inline constexpr uint8_t kLanProtocol = 2;

// what a host says of itself
struct LanReply {
  // chosen at random per session, so a host heard twice (by broadcast and
  // by loopback) is listed once
  uint32_t Id = 0;
  // the port its match listens on
  uint16_t Port = 0;
  uint8_t Joined = 0;
  uint8_t Machines = 0;
  std::string Name;
};

// how a host is advertised: the game it plays, whose probes it answers, what
// it is listed as, and the port it answers on (0 for any free one)
struct LanAdvert {
  std::string Game;
  std::string Name;
  uint16_t DiscoveryPort = kDefaultDiscoveryPort;
};

// a host as a browser lists it: what it said, and the address it said it from
struct LanGame {
  LanReply Host;
  std::string Address;
};

// asks for hosts of Game, a name no other game uses, of up to kLanNameMax
// bytes
std::vector<uint8_t> EncodeLanProbe(const std::string& Game);
bool IsLanProbe(const std::vector<uint8_t>& Bytes, const std::string& Game);
// a Name longer than kLanNameMax is cut there, at the start of a character
std::vector<uint8_t> EncodeLanReply(const LanReply& Reply);
// nothing for bytes cut short, too long, or from another program or build
std::optional<LanReply> DecodeLanReply(const std::vector<uint8_t>& Bytes);

// how a host is listed: its name, or its address if it has none, and how
// many machines are in: "den pc   2 of 4 machines", or "... full"
std::string LanGameLine(const LanGame& Game);

// the hosts a browser has heard from, in the order first heard. a host not
// heard from for longer than Patience is gone
class LanGameList {
 public:
  using Clock = std::chrono::steady_clock;
  explicit LanGameList(std::chrono::milliseconds Patience);

  // whether the list changed. a host keeps the address it was first heard
  // from, so one heard from two doesn't flip between them
  bool Heard(const LanReply& Reply, const std::string& Address,
             Clock::time_point Now);
  // drops the hosts gone by Now. whether any were
  bool Forget(Clock::time_point Now);

  const std::vector<LanGame>& Games() const { return Listed; }

 private:
  std::chrono::milliseconds Patience;
  std::vector<LanGame> Listed;
  // when each of Listed was last heard
  std::vector<Clock::time_point> LastHeard;
};

// a non-blocking UDP socket for discovery. ENet must be started first
class LanSocket {
 public:
  // bound to Port, or any free one for 0. Shared lets several hosts on one
  // machine answer on the same port. null if it can't be bound
  static std::unique_ptr<LanSocket> Open(uint16_t Port, bool Shared);
  ~LanSocket();
  LanSocket(const LanSocket&) = delete;
  LanSocket& operator=(const LanSocket&) = delete;

  uint16_t Port() const;

  struct Datagram {
    std::vector<uint8_t> Bytes;
    std::string From;
    uint16_t FromPort = 0;
  };
  // To is an IPv4 address in dots. whether it was sent
  bool Send(const std::string& To, uint16_t ToPort,
            const std::vector<uint8_t>& Bytes);
  // the next datagram waiting, or nothing
  std::optional<Datagram> Receive();
  // returns once a datagram is waiting, or after Timeout
  void Wait(std::chrono::milliseconds Timeout);

 private:
  explicit LanSocket(intptr_t Opened) : Handle(Opened) {}
  // an ENetSocket, kept as an integer so this header needn't include ENet
  intptr_t Handle;
};
