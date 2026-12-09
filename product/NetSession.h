// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <atomic>
#include <chrono>  // NOLINT(build/c++11)
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <thread>  // NOLINT(build/c++11)
#include <vector>

#include "ErrorReporter.h"
#include "EventBus.h"
#include "EventQueue.h"
#include "Lockstep.h"

struct _ENetHost;
struct _ENetPeer;

// this machine's bundle for a tick, for the network thread to send to every
// other machine. queued on NetSession::Outgoing by the world thread
struct SendBundleEvent {
  TickBundle Bundle;
};

// a machine has gone, queued on NetSession::Incoming beside the TickBundles
// that arrive
struct PeerLeftEvent {
  int Peer;
};

// the connection to the other machines in a match, over ENet (reliable UDP).
// the machines are a star: everyone connects to the host, and the host passes
// each machine's bundles on to the rest.
//
// a match is set up before the game starts, on the calling thread: the host
// Listens and WaitsForPlayers, the others Join. once it is set up, a network
// thread of its own sends and receives, and the world thread talks to it only
// through the two queues (AGENTS.md rule 1)
class NetSession {
 public:
  // listens on Port, or on any free port for 0, as the host. null, reported,
  // if the network can't be started or the port is taken
  static std::unique_ptr<NetSession> Listen(uint16_t Port);

  // the host: waits until Match.Peers - 1 machines have joined, numbers them
  // in the order they came, and sends each the match. false, reported, if
  // they haven't all come by Timeout
  bool WaitForPlayers(const MatchSettings& Match,
                      std::chrono::milliseconds Timeout);

  // connects to the host at Address:Port and waits for the match to start.
  // null, reported, if it can't, or the host says nothing by Timeout
  static std::unique_ptr<NetSession> Join(const std::string& Address,
                                          uint16_t Port,
                                          std::chrono::milliseconds Timeout);

  ~NetSession();
  NetSession(const NetSession&) = delete;
  NetSession& operator=(const NetSession&) = delete;

  // the port the host is listening on
  uint16_t Port() const;
  // the match, once it has started. this machine is Settings().LocalPeer
  const MatchSettings& Settings() const { return Match; }

  // SendBundleEvents, from the world thread
  EventQueue* Outgoing() { return &OutgoingQueue; }
  // TickBundles and PeerLeftEvents, for the world thread. it dispatches them
  // onto its own bus
  EventQueue* Incoming() { return &IncomingQueue; }

 private:
  NetSession();

  bool StartEnet();
  void StartThread();
  void Run();
  void Receive(_ENetPeer* From, const std::vector<uint8_t>& Message);
  void Send(_ENetPeer* To, const std::vector<uint8_t>& Message);
  void SendBundle(const TickBundle& Bundle);
  void Left(int Peer);

  ErrorReporter Reporter;
  bool EnetStarted = false;
  _ENetHost* Host = nullptr;
  bool IsHost = false;
  MatchSettings Match;
  // the machines this one is connected to, by peer: the host knows every
  // other machine, the rest only the host
  std::map<int, _ENetPeer*> Connected;

  EventBus NetBus;
  EventQueue OutgoingQueue{&NetBus};
  EventQueue IncomingQueue;
  std::atomic<bool> Stopping{false};
  std::thread Thread;
};
