// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <atomic>
#include <chrono>  // NOLINT(build/c++11)
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <thread>  // NOLINT(build/c++11)
#include <vector>

#include "engine/core/ErrorReporter.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/net/LanDiscovery.h"
#include "engine/net/LobbySeats.h"
#include "engine/net/Lockstep.h"

struct _ENetHost;
struct _ENetPeer;

// this machine's bundle for a tick, for the network thread to send to every
// other machine. queued on NetSession::Outgoing by the world thread
struct SendBundleEvent {
  TickBundle Bundle;
};

// a machine has left. ticks from From on don't wait for it (Lockstep::Drop).
// peer 0 is the host: without it no bundle reaches anyone, so the match ends
struct PeerLeftEvent {
  int Peer;
  uint64_t From = 0;
};

// what the lobby posts to the queue it was given, for the main thread:

// how many machines are in, this one included, of the most the match takes.
// a guest hears it from the host
struct LobbyStatusEvent {
  int Joined = 0;
  int Machines = 0;
};

// every machine's seats, the host's first, then each guest's in the order
// it joined: the order their players are numbered in. sent whenever a
// machine's seats change, or a machine comes or goes
struct LobbyRosterEvent {
  std::vector<LobbySeat> Seats;
};

// the host's game terms (MatchSettings::GameTerms), for its guests to show.
// on the host's Outgoing whenever they change; a guest hears them
// on its lobby queue
struct LobbyTermsEvent {
  std::vector<uint8_t> Terms;
};

// on Outgoing, from the main thread: this machine's seats, whenever they
// change in the lobby. only whether each is a controller is read
struct LocalSeatsEvent {
  std::vector<LobbySeat> Seats;
};

// on the host's Outgoing: start the match with every machine in. does
// nothing until at least one guest is
struct StartMatchRequestEvent {};

// the host has started the match: reply with a SeatsEvent saying how many
// seats this machine plays, and add no more
struct SeatsWantedEvent {};

// the match has started, with this machine as Match.LocalPeer. from here
// the session is the match's transport (Incoming, Outgoing)
struct MatchStartedEvent {
  MatchSettings Match;
};

// the lobby is over without a match: the host closed it, or couldn't be
// reached. the session is no use any more
struct LobbyEndedEvent {
  std::string Why;
};

// the reply to a SeatsWantedEvent, on Outgoing. Terms are the host's
// game terms, which every machine starts from; a guest's are ignored
struct SeatsEvent {
  int Seats = 1;
  std::vector<uint8_t> Terms;
};

// the connection to the other machines in a match, over ENet (reliable UDP).
// the machines are a star: everyone connects to the host, and the host passes
// each machine's bundles on to the rest.
//
// everything runs on a network thread of its own, the lobby included, so the
// game goes on drawing while machines join: the main thread hears how the
// lobby goes on the queue it handed in, and answers on Outgoing. once the
// match starts the world thread talks to it through Incoming and Outgoing
// (AGENTS.md rule 1)
//
// the lobby: guests connect to the host, up to Machines in all, and every
// machine is shown every machine's seats as they change (LobbyRosterEvent)
// and the host's game terms (LobbyTermsEvent). when the host starts it,
// every machine is asked for its seats, the host numbers the guests in the
// order they came and gives each its first player id (FirstPlayerIds), and
// the match starts. a guest that leaves before then is forgotten, and the
// host has to start again. while it waits for machines, a host given a
// LanAdvert also answers LAN browsers' probes (LanDiscovery.h)
class NetSession {
 public:
  // listens on Port, or on any free port for 0, for a match of up to
  // Machines machines, this one included. null, reported, if the network
  // can't be started, the port is taken, or Machines isn't 2 to 16. a host
  // whose Advert can't be bound is reported, and only joined by address
  static std::unique_ptr<NetSession> Listen(
      uint16_t Port, int Machines, EventQueue* Lobby,
      const std::optional<LanAdvert>& Advert = std::nullopt);

  // connects to the host at Address:Port. null, reported, if the address
  // can't be read. a host that doesn't answer within ConnectTimeout ends
  // the lobby (LobbyEndedEvent)
  static std::unique_ptr<NetSession> Join(
      const std::string& Address, uint16_t Port, EventQueue* Lobby,
      std::chrono::milliseconds ConnectTimeout = std::chrono::seconds(5));

  ~NetSession();
  NetSession(const NetSession&) = delete;
  NetSession& operator=(const NetSession&) = delete;

  // the port the host is listening on
  uint16_t Port() const;
  // the port the host answers probes on, or 0 if it isn't advertised
  uint16_t DiscoveryPort() const;
  // the match. only once its MatchStartedEvent has been received
  const MatchSettings& Settings() const { return Match; }

  // SendBundleEvents from the world thread, and SeatsEvents from the main
  EventQueue* Outgoing() { return &OutgoingQueue; }
  // TickBundles and PeerLeftEvents, for the world thread. it dispatches them
  // onto its own bus
  EventQueue* Incoming() { return &IncomingQueue; }

 private:
  explicit NetSession(EventQueue* Lobby);

  enum class Stage { Connecting, Waiting, Seating, Playing, Ended };

  bool StartEnet();
  void StartThread();
  void Run();
  void OnConnect(_ENetPeer* Peer);
  void OnDisconnect(_ENetPeer* Peer);
  void Receive(_ENetPeer* From, const std::vector<uint8_t>& Message);
  void Send(_ENetPeer* To, const std::vector<uint8_t>& Message);
  void SendBundle(const TickBundle& Bundle);
  void Left(int Peer);

  // the lobby's steps, on the network thread
  void PostStatus();
  // the host's: every machine's seats, to its own lobby and every guest
  void PostRoster();
  // a guest's: its seats, to the host
  void SendSeats();
  void SendTerms(_ENetPeer* To);
  void AskForSeats();
  void TakeSeats(int Peer, int Seats);
  void StartMatch();
  void EndLobby(const std::string& Why);
  // the host's, while it waits for machines: replies to every probe
  void AnswerProbes();

  ErrorReporter Reporter;
  EventQueue* LobbyQueue;
  bool EnetStarted = false;
  _ENetHost* Host = nullptr;
  bool IsHost = false;
  Stage At = Stage::Connecting;
  std::chrono::steady_clock::time_point ConnectDeadline;
  MatchSettings Match;
  // the host's: the most machines the match takes
  int MostMachines = 0;
  // this machine's seats, as the main thread last said
  std::vector<LobbySeat> LocalSeats;
  // whether the host has said its game terms
  bool HasTerms = false;
  // the host's, in the lobby: the guests in the order they came, the seats
  // each has said it has, and how many seats each machine has said it plays
  // once asked, by peer
  std::vector<_ENetPeer*> Guests;
  std::map<_ENetPeer*, std::vector<bool>> GuestSeats;
  std::map<int, int> SeatsOf;
  // the machines this one is connected to, by peer: the host knows every
  // other machine, the rest only the host
  std::map<int, _ENetPeer*> Connected;
  // the host's: the tick after the last bundle it relayed from each machine,
  // which is where everyone stops waiting for one that leaves
  std::map<int, uint64_t> RelayedUntil;
  // the host's, if advertised: the socket probes arrive on, the game whose
  // probes it answers, and what it replies (Joined and Machines are filled in
  // as it does)
  std::unique_ptr<LanSocket> Advertiser;
  std::string AdvertisedGame;
  LanReply Advert;

  EventBus NetBus;
  EventQueue OutgoingQueue{&NetBus};
  EventQueue IncomingQueue;
  std::atomic<bool> Stopping{false};
  std::thread Thread;
};
