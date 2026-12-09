// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <vector>

#include "SimCommand.h"

// one peer's commands for one tick, and the hash of its simulation after an
// earlier tick, as sent to every other peer every tick, empty or not: an
// empty bundle is how a peer says it has nothing for that tick
struct TickBundle {
  uint64_t Tick = 0;
  int Peer = 0;
  std::vector<QueuedCommand> Commands;
  // the hash of the sender's simulation once HashedTick was applied
  // (HashSimulation), or no hash yet
  uint64_t HashedTick = 0;
  uint64_t Hash = 0;
  bool HasHash = false;
};

// deterministic lockstep: every peer runs the whole simulation, and only
// commands go between them. a command given on tick T is applied on tick
// T + InputDelay by every peer, which gives it that long to arrive, and no
// peer applies a tick until it has every peer's bundle for it.
//
// no transport and no threads: the world thread hands it what it sent and
// what arrived, and asks whether the next tick can run
class Lockstep {
 public:
  Lockstep(int LocalPeer, std::set<int> Peers, uint64_t InputDelay);

  // this peer's commands given on tick Now, put off to Now + InputDelay,
  // with the hash of its simulation after tick Now - 1 if there was one.
  // the bundle is kept for this peer and returned for sending to the rest
  TickBundle Schedule(uint64_t Now, std::vector<QueuedCommand> Commands,
                      std::optional<uint64_t> PreviousHash);

  // a bundle from another peer. one from a peer not in the game, or for a
  // tick already applied, is dropped
  void Receive(TickBundle Bundle);

  // whether every peer's bundle for Tick is here. the first InputDelay ticks
  // need none: nothing could have been given for them
  bool Ready(uint64_t Tick) const;

  // every peer's commands for a ready tick, in (tick, player, sequence)
  // order, which is the same on every peer. the tick is forgotten after
  std::vector<QueuedCommand> Take(uint64_t Tick);

  // the earliest tick whose hash a peer sent that isn't this peer's own
  std::optional<uint64_t> DesyncedAt() const { return Desync; }

  uint64_t InputDelay() const { return Delay; }

 private:
  int Local;
  std::set<int> Everyone;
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
};
