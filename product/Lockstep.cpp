// Copyright (c) 2026 Henry Frodsham
#include "Lockstep.h"

#include <algorithm>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace {
// hashes further back than this are forgotten. a peer can't be more than the
// input delay ahead, and its hash is never more than that behind, so this
// only matters for a peer that has stopped answering
constexpr uint64_t kHashWindow = 1024;
}  // namespace

Lockstep::Lockstep(int LocalPeer, std::set<int> Peers, uint64_t InputDelay)
    : Local(LocalPeer), Everyone(std::move(Peers)), Delay(InputDelay) {
  Everyone.insert(Local);
}

TickBundle Lockstep::Schedule(uint64_t Now, std::vector<QueuedCommand> Commands,
                              std::optional<uint64_t> PreviousHash) {
  TickBundle Bundle;
  Bundle.Tick = Now + Delay;
  Bundle.Peer = Local;
  for (QueuedCommand& Command : Commands) {
    Command.Tick = Bundle.Tick;
  }
  Bundle.Commands = std::move(Commands);
  if (PreviousHash && Now > 0) {
    Bundle.HasHash = true;
    Bundle.HashedTick = Now - 1;
    Bundle.Hash = *PreviousHash;
    OwnHashes[Bundle.HashedTick] = Bundle.Hash;
    for (uint64_t Early : EarlyHashes[Bundle.HashedTick]) {
      Compare(Bundle.HashedTick, Early);
    }
    EarlyHashes.erase(Bundle.HashedTick);
  }
  Waiting[Bundle.Tick][Local] = Bundle;
  return Bundle;
}

void Lockstep::Receive(TickBundle Bundle) {
  if (!Everyone.contains(Bundle.Peer) || Bundle.Peer == Local ||
      Bundle.Tick < NextToApply) {
    return;
  }
  if (Bundle.HasHash) {
    if (OwnHashes.contains(Bundle.HashedTick)) {
      Compare(Bundle.HashedTick, Bundle.Hash);
    } else if (Bundle.HashedTick + kHashWindow >= NextToApply) {
      EarlyHashes[Bundle.HashedTick].push_back(Bundle.Hash);
    }
  }
  // a peer's commands are stamped by that peer, but only the bundle's tick
  // and peer are trusted
  for (QueuedCommand& Command : Bundle.Commands) {
    Command.Tick = Bundle.Tick;
  }
  const uint64_t Tick = Bundle.Tick;
  const int Peer = Bundle.Peer;
  Waiting[Tick][Peer] = std::move(Bundle);
}

void Lockstep::Drop(int Peer) {
  if (Peer != Local) {
    Everyone.erase(Peer);
  }
}

bool Lockstep::Ready(uint64_t Tick) const {
  if (Tick < Delay) {
    return true;
  }
  auto Found = Waiting.find(Tick);
  if (Found == Waiting.end()) {
    return false;
  }
  // every peer still in the game, which a dropped peer's bundle doesn't count
  // towards
  return std::all_of(Everyone.begin(), Everyone.end(), [&Found](int Peer) {
    return Found->second.contains(Peer);
  });
}

std::vector<QueuedCommand> Lockstep::Take(uint64_t Tick) {
  std::vector<QueuedCommand> Commands;
  auto Found = Waiting.find(Tick);
  if (Found != Waiting.end()) {
    for (auto& [Peer, Bundle] : Found->second) {
      for (QueuedCommand& Command : Bundle.Commands) {
        Commands.push_back(std::move(Command));
      }
    }
    Waiting.erase(Found);
  }
  std::sort(Commands.begin(), Commands.end(),
            [](const QueuedCommand& A, const QueuedCommand& B) {
              return std::tie(A.Tick, A.PlayerId, A.Sequence) <
                     std::tie(B.Tick, B.PlayerId, B.Sequence);
            });
  NextToApply = std::max(NextToApply, Tick + 1);
  if (NextToApply > kHashWindow) {
    const uint64_t Oldest = NextToApply - kHashWindow;
    OwnHashes.erase(OwnHashes.begin(), OwnHashes.lower_bound(Oldest));
    EarlyHashes.erase(EarlyHashes.begin(), EarlyHashes.lower_bound(Oldest));
  }
  return Commands;
}

void Lockstep::Compare(uint64_t Tick, uint64_t Hash) {
  if (OwnHashes.at(Tick) != Hash && (!Desync || Tick < *Desync)) {
    Desync = Tick;
  }
}
