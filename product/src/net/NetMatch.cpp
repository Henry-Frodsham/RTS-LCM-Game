// Copyright (c) 2026 Henry Frodsham
#include "net/NetMatch.h"

#include <fmt/format.h>

#include <set>
#include <string>

#include "net/NetSession.h"
#include "sim/StateHash.h"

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
      Outgoing(Out),
      LocalPeer(Match.LocalPeer) {
  Bus.Subscribe<TickBundle>(
      [this](const TickBundle& Bundle) { Step.Receive(Bundle); });
  Bus.Subscribe<PeerLeftEvent>([this](const PeerLeftEvent& Event) {
    if (Event.Peer == 0 && LocalPeer != 0) {
      End("the host left");
      return;
    }
    Step.Drop(Event.Peer, Event.From);
    Reporter.Report(ErrorDetail::CreateError(
        ErrorCode::NET_PEER_LEFT,
        fmt::format("machine {}, from match tick {}", Event.Peer, Event.From)));
  });
}

void NetMatch::End(const std::string& Why) {
  if (!HasEnded) {
    HasEnded = true;
    Reporter.Report(
        ErrorDetail::CreateError(ErrorCode::NET_MATCH_ENDED, Why));
  }
}

bool NetMatch::TryStep(WorldManager* World) {
  Incoming->Dispatch(Bus);
  if (HasEnded) {
    return false;
  }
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
  if (!World->Step(Step.Take(Now))) {
    End(fmt::format("match tick {} failed here", Now));
    return false;
  }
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
