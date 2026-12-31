// Copyright (c) 2026 Henry Frodsham
#include "net/NetMatch.h"

#include <fmt/format.h>

#include <algorithm>
#include <optional>
#include <set>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "engine/net/NetSession.h"
#include "net/CommandCodec.h"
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

std::optional<std::vector<QueuedCommand>> NetMatch::TakeCommands() {
  std::vector<QueuedCommand> Commands;
  for (const TickBundle& Bundle : Step.Take(Now)) {
    std::optional<std::vector<QueuedCommand>> Given =
        CommandCodec::DecodeAll(Bundle.Commands);
    if (!Given) {
      Reporter.Report(ErrorDetail::CreateError(
          ErrorCode::NET_BAD_MESSAGE,
          fmt::format("machine {}'s commands for match tick {}", Bundle.Peer,
                      Now)));
      End(fmt::format("match tick {}'s commands couldn't be read", Now));
      return std::nullopt;
    }
    for (QueuedCommand& Command : *Given) {
      // a command is stamped where it was given, but only the bundle's tick
      // is trusted
      Command.Tick = Bundle.Tick;
      Commands.push_back(std::move(Command));
    }
  }
  std::sort(Commands.begin(), Commands.end(),
            [](const QueuedCommand& A, const QueuedCommand& B) {
              return std::tie(A.Tick, A.PlayerId, A.Sequence) <
                     std::tie(B.Tick, B.PlayerId, B.Sequence);
            });
  return Commands;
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
        Now, CommandCodec::EncodeAll(World->CompFactory->CommandQueue->Take()),
        LastHash)});
    Scheduled = true;
  }
  if (!Step.Ready(Now)) {
    return false;
  }
  std::optional<std::vector<QueuedCommand>> Commands = TakeCommands();
  if (!Commands) {
    return false;
  }
  if (!World->Step(std::move(*Commands))) {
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
