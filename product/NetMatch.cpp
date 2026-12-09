// Copyright (c) 2026 Henry Frodsham
#include "NetMatch.h"

#include <fmt/format.h>

#include <set>

#include "NetSession.h"
#include "StateHash.h"

namespace {
std::set<int> OthersIn(const MatchSettings& Match) {
  std::set<int> Others;
  for (int Peer = 0; Peer < Match.Peers; ++Peer) {
    if (Peer != Match.LocalPeer) {
      Others.insert(Peer);
    }
  }
  return Others;
}
}  // namespace

NetMatch::NetMatch(const MatchSettings& Match, EventQueue* In,
                   EventQueue* Out)
    : Step(Match.LocalPeer, OthersIn(Match), Match.InputDelay),
      Incoming(In),
      Outgoing(Out) {
  Bus.Subscribe<TickBundle>(
      [this](const TickBundle& Bundle) { Step.Receive(Bundle); });
  Bus.Subscribe<PeerLeftEvent>([this](const PeerLeftEvent& Event) {
    Step.Drop(Event.Peer);
    Reporter.Report(ErrorDetail::CreateError(
        ErrorCode::NET_PEER_LEFT, fmt::format("machine {}", Event.Peer)));
  });
}

bool NetMatch::TryStep(WorldManager* World) {
  Incoming->Dispatch(Bus);
  if (!Started) {
    if (World->CompFactory->CurrentGlobe() == nullptr) {
      World->Step();
      return true;
    }
    Started = true;
  }

  if (!Scheduled) {
    Outgoing->Enqueue(SendBundleEvent{Step.Schedule(
        Now, World->CompFactory->CommandQueue->Take(), LastHash)});
    Scheduled = true;
  }
  if (!Step.Ready(Now)) {
    return false;
  }
  World->Step(Step.Take(Now));
  LastHash = HashSimulation(World->GetRegistry());
  ++Now;
  Scheduled = false;

  if (Step.DesyncedAt() && !DesyncReported) {
    DesyncReported = true;
    Reporter.Report(ErrorDetail::CreateError(
        ErrorCode::NET_DESYNC,
        fmt::format("from match tick {}", *Step.DesyncedAt())));
  }
  return true;
}
