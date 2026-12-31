// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <vector>

#include "engine/input/PlayerNumbering.h"

// one peer's commands for one tick, and the hash of its simulation after an
// earlier tick, as sent to every other peer every tick, empty or not: an
// empty bundle is how a peer says it has nothing for that tick
struct TickBundle {
  uint64_t Tick = 0;
  int Peer = 0;
  // as the game encoded them. nothing here reads them
  std::vector<uint8_t> Commands;
  // the hash of the sender's simulation once HashedTick was applied
  // (HashSimulation), or no hash yet
  uint64_t HashedTick = 0;
  uint64_t Hash = 0;
  bool HasHash = false;
};

// the terms of a match, which the host sends each machine as it starts: the
// peers are numbered 0 (the host) to Peers - 1, and every one starts its
// simulation from the same GameTerms, so they start the same
struct MatchSettings {
  int LocalPeer = 0;
  int Peers = 1;
  // the player id of this machine's first seat (PlayerNumbering.h)
  int FirstPlayerId = 1;
  // what the game's simulation starts from, as the game encoded it. nothing
  // here reads it
  std::vector<uint8_t> GameTerms;
  // in ticks: 3 is 150 ms, time enough for a command to cross the internet
  uint64_t InputDelay = 3;
};

// each peer's first player id, from how many seats each plays: the host's
// seats are 1 onwards, and each later peer's follow on from the one before
std::vector<int> FirstPlayerIds(const std::vector<int>& SeatsByPeer);

// deterministic lockstep: every peer runs the whole simulation, and only
// commands go between them. a command given on tick T is applied on tick
// T + InputDelay by every peer, which gives it that long to arrive, and no
// peer applies a tick until it has every peer's bundle for it.
//
// what a command is, and the order a tick's are applied in, are the game's:
// here they are only bytes. no transport and no threads either: the world
// thread hands it what it sent and what arrived, and asks whether the next
// tick can run
class Lockstep {
 public:
  Lockstep(int LocalPeer, std::set<int> Peers, uint64_t InputDelay);

  // this peer's commands given on tick Now, put off to Now + InputDelay,
  // with the hash of its simulation after tick Now - 1 if there was one.
  // the bundle is kept for this peer and returned for sending to the rest
  TickBundle Schedule(uint64_t Now, std::vector<uint8_t> Commands,
                      std::optional<uint64_t> PreviousHash);

  // a bundle from another peer. one from a peer not in the game, or for a
  // tick already applied, is dropped
  void Receive(TickBundle Bundle);

  // whether every peer's bundle for Tick is here. the first InputDelay ticks
  // need none: nothing could have been given for them
  bool Ready(uint64_t Tick) const;

  // every peer's bundle for a ready tick, in peer order, which is the same
  // on every peer. the tick is forgotten after
  std::vector<TickBundle> Take(uint64_t Tick);

  // a peer has left: ticks from From on don't wait for its bundles. the host
  // decides From, the tick after the last bundle it relayed from the peer,
  // and tells everyone, so every peer stops waiting at the same tick
  void Drop(int Peer, uint64_t From);

  // the earliest tick whose hash a peer sent that isn't this peer's own
  std::optional<uint64_t> DesyncedAt() const { return Desync; }

  uint64_t InputDelay() const { return Delay; }

 private:
  int Local;
  std::set<int> Everyone;
  // peers that have left, and the first tick each no longer counts for
  std::map<int, uint64_t> LeftFrom;
  uint64_t Delay;
  uint64_t NextToApply = 0;
  // the bundles waiting, by tick then peer
  std::map<uint64_t, std::map<int, TickBundle>> Waiting;
  // this peer's own hashes, by tick, kept until every peer's is compared
  std::map<uint64_t, uint64_t> OwnHashes;
  // peers' hashes that came before this peer's own for that tick
  std::map<uint64_t, std::vector<uint64_t>> EarlyHashes;
  std::optional<uint64_t> Desync;

  void Compare(uint64_t Tick, uint64_t Hash);
  // whether Tick waits for Peer's bundle
  bool Counts(int Peer, uint64_t Tick) const;
};
