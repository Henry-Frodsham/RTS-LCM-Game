// Copyright (c) 2026 Henry Frodsham
// ENet is MIT licensed, see EnetLicense.txt
#include "engine/net/LanBrowser.h"

#include <enet/enet.h>
#include <fmt/format.h>

#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {
using std::chrono::milliseconds;
constexpr milliseconds kProbeEvery{1000};
// a few probes unanswered, so one lost datagram doesn't drop a host
constexpr milliseconds kPatience{3500};
// how long the thread waits for a reply before looking at the clock again
constexpr milliseconds kWaitSlice{50};
}  // namespace

LanBrowser::LanBrowser(EventQueue* Out, const std::string& GameName,
                       uint16_t DiscoveryPort,
                       std::vector<std::string> ProbeTargets)
    : Games(Out),
      Game(GameName),
      Port(DiscoveryPort),
      Targets(std::move(ProbeTargets)),
      Heard(kPatience) {}

std::unique_ptr<LanBrowser> LanBrowser::Start(
    EventQueue* Out, const std::string& Game, uint16_t DiscoveryPort,
    std::vector<std::string> Targets) {
  std::unique_ptr<LanBrowser> Browser(
      new LanBrowser(Out, Game, DiscoveryPort, std::move(Targets)));
  if (enet_initialize() != 0) {
    Browser->Reporter.Report(ErrorDetail::CreateError(
        ErrorCode::NET_DISCOVERY_FAILED, "ENet could not be started"));
    return nullptr;
  }
  Browser->EnetStarted = true;
  Browser->Socket = LanSocket::Open(0, false);
  if (!Browser->Socket) {
    Browser->Reporter.Report(ErrorDetail::CreateError(
        ErrorCode::NET_DISCOVERY_FAILED,
        "could not open a socket to look for games with"));
    return nullptr;
  }
  Browser->Thread = std::thread([Raw = Browser.get()]() { Raw->Run(); });
  return Browser;
}

LanBrowser::~LanBrowser() {
  if (Thread.joinable()) {
    Stopping = true;
    Thread.join();
  }
  Socket.reset();
  if (EnetStarted) {
    enet_deinitialize();
  }
}

void LanBrowser::Run() {
  auto NextProbe = LanGameList::Clock::now();
  while (!Stopping) {
    if (LanGameList::Clock::now() >= NextProbe) {
      Probe();
      NextProbe += kProbeEvery;
    }
    Socket->Wait(kWaitSlice);
    bool Changed = false;
    const auto Now = LanGameList::Clock::now();
    while (std::optional<LanSocket::Datagram> Got = Socket->Receive()) {
      if (std::optional<LanReply> Reply = DecodeLanReply(Got->Bytes)) {
        Changed |= Heard.Heard(*Reply, Got->From, Now);
      }
    }
    Changed |= Heard.Forget(Now);
    if (Changed) {
      Games->Enqueue(LanGamesEvent{Heard.Games()});
    }
  }
}

// a target that can't be sent to, say broadcast on a machine with no
// network, is skipped: the rest may still find something
void LanBrowser::Probe() {
  const std::vector<uint8_t> Bytes = EncodeLanProbe(Game);
  for (const std::string& Target : Targets) {
    Socket->Send(Target, Port, Bytes);
  }
}
