// Copyright (c) 2026 Henry Frodsham
// ENet is MIT licensed, see EnetLicense.txt
#include "NetSession.h"

#include <enet/enet.h>
#include <fmt/format.h>

#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "CommandCodec.h"

namespace {
// the first byte of every message
enum MessageType : uint8_t { kWelcome = 1, kBundle = 2, kPeerLeft = 3 };

constexpr size_t kChannels = 1;
constexpr size_t kMaxPeers = 16;
// how long one wait for the network lasts, in ms. short, so the thread sees
// what the world thread has queued soon after it is queued
constexpr enet_uint32 kServiceMs = 1;

int PeerOf(const ENetPeer* Peer) {
  return static_cast<int>(reinterpret_cast<intptr_t>(Peer->data));
}
void NamePeer(ENetPeer* Peer, int Index) {
  Peer->data = reinterpret_cast<void*>(static_cast<intptr_t>(Index));
}
}  // namespace

NetSession::NetSession() = default;

NetSession::~NetSession() {
  if (Thread.joinable()) {
    Stopping = true;
    Thread.join();
  }
  if (Host != nullptr) {
    // a goodbye, so the others hear at once rather than when they time out
    for (auto& [Index, Peer] : Connected) {
      enet_peer_disconnect_now(Peer, 0);
    }
    enet_host_flush(Host);
    enet_host_destroy(Host);
  }
  if (EnetStarted) {
    enet_deinitialize();
  }
}

bool NetSession::StartEnet() {
  if (enet_initialize() != 0) {
    Reporter.Report(ErrorDetail::CreateError(ErrorCode::NET_START_FAILED,
                                             "ENet could not be started"));
    return false;
  }
  EnetStarted = true;
  return true;
}

std::unique_ptr<NetSession> NetSession::Listen(uint16_t Port) {
  std::unique_ptr<NetSession> Session(new NetSession());
  if (!Session->StartEnet()) {
    return nullptr;
  }
  ENetAddress Address;
  Address.host = ENET_HOST_ANY;
  Address.port = Port;
  Session->Host = enet_host_create(&Address, kMaxPeers, kChannels, 0, 0);
  if (Session->Host == nullptr) {
    Session->Reporter.Report(ErrorDetail::CreateError(
        ErrorCode::NET_START_FAILED,
        fmt::format("could not listen on port {}: is it in use?", Port)));
    return nullptr;
  }
  Session->IsHost = true;
  return Session;
}

uint16_t NetSession::Port() const {
  return Host == nullptr ? 0 : Host->address.port;
}

bool NetSession::WaitForPlayers(const MatchSettings& Terms,
                                std::chrono::milliseconds Timeout) {
  Match = Terms;
  Match.LocalPeer = 0;
  if (Match.Peers < 1 || static_cast<size_t>(Match.Peers) > kMaxPeers) {
    Reporter.Report(ErrorDetail::CreateError(
        ErrorCode::NET_LOBBY_FAILED,
        fmt::format("a match is 1 to {} machines, not {}", kMaxPeers,
                    Match.Peers)));
    return false;
  }
  // in the order they came, which a machine leaving before the start
  // doesn't lose
  std::vector<ENetPeer*> Joined;
  Reporter.Report(ErrorDetail::CreateError(
      ErrorCode::NET_LOBBY_PROGRESS,
      fmt::format("waiting on port {} for {} more machines", Port(),
                  Match.Peers - 1)));
  const auto Deadline = std::chrono::steady_clock::now() + Timeout;
  while (static_cast<int>(Joined.size()) < Match.Peers - 1) {
    if (std::chrono::steady_clock::now() >= Deadline) {
      Reporter.Report(ErrorDetail::CreateError(
          ErrorCode::NET_LOBBY_FAILED,
          fmt::format("{} of the {} other machines joined in time",
                      Joined.size(), Match.Peers - 1)));
      return false;
    }
    ENetEvent Event;
    if (enet_host_service(Host, &Event, 50) <= 0) {
      continue;
    }
    if (Event.type == ENET_EVENT_TYPE_CONNECT) {
      Joined.push_back(Event.peer);
      Reporter.Report(ErrorDetail::CreateError(
          ErrorCode::NET_LOBBY_PROGRESS,
          fmt::format("{} of {} joined", Joined.size(), Match.Peers - 1)));
    } else if (Event.type == ENET_EVENT_TYPE_DISCONNECT) {
      std::erase(Joined, Event.peer);
    } else if (Event.type == ENET_EVENT_TYPE_RECEIVE) {
      enet_packet_destroy(Event.packet);
    }
  }

  for (size_t Index = 0; Index < Joined.size(); ++Index) {
    const int Peer = static_cast<int>(Index) + 1;
    NamePeer(Joined[Index], Peer);
    Connected[Peer] = Joined[Index];
    MatchSettings Theirs = Match;
    Theirs.LocalPeer = Peer;
    std::vector<uint8_t> Welcome{kWelcome};
    CommandCodec::EncodeMatch(Theirs, &Welcome);
    Send(Joined[Index], Welcome);
  }
  enet_host_flush(Host);
  StartThread();
  return true;
}

std::unique_ptr<NetSession> NetSession::Join(
    const std::string& Address, uint16_t Port,
    std::chrono::milliseconds Timeout) {
  std::unique_ptr<NetSession> Session(new NetSession());
  if (!Session->StartEnet()) {
    return nullptr;
  }
  ErrorReporter& Reporter = Session->Reporter;
  Session->Host = enet_host_create(nullptr, 1, kChannels, 0, 0);
  ENetAddress HostAddress;
  if (Session->Host == nullptr ||
      enet_address_set_host(&HostAddress, Address.c_str()) != 0) {
    Reporter.Report(ErrorDetail::CreateError(
        ErrorCode::NET_START_FAILED,
        fmt::format("could not find the host {}", Address)));
    return nullptr;
  }
  HostAddress.port = Port;
  ENetPeer* ToHost =
      enet_host_connect(Session->Host, &HostAddress, kChannels, 0);
  if (ToHost == nullptr) {
    Reporter.Report(ErrorDetail::CreateError(
        ErrorCode::NET_START_FAILED,
        fmt::format("could not connect to {}:{}", Address, Port)));
    return nullptr;
  }
  NamePeer(ToHost, 0);
  Reporter.Report(ErrorDetail::CreateError(
      ErrorCode::NET_LOBBY_PROGRESS,
      fmt::format("waiting for {}:{} to start the match", Address, Port)));

  const auto Deadline = std::chrono::steady_clock::now() + Timeout;
  while (std::chrono::steady_clock::now() < Deadline) {
    ENetEvent Event;
    if (enet_host_service(Session->Host, &Event, 50) <= 0) {
      continue;
    }
    if (Event.type == ENET_EVENT_TYPE_DISCONNECT) {
      break;
    }
    if (Event.type != ENET_EVENT_TYPE_RECEIVE) {
      continue;
    }
    const std::vector<uint8_t> Message(
        Event.packet->data, Event.packet->data + Event.packet->dataLength);
    enet_packet_destroy(Event.packet);
    size_t Offset = 1;
    std::optional<MatchSettings> Match;
    if (!Message.empty() && Message[0] == kWelcome) {
      Match = CommandCodec::DecodeMatch(Message, &Offset);
    }
    if (!Match) {
      Reporter.Report(ErrorDetail::CreateError(
          ErrorCode::NET_BAD_MESSAGE, "the host's welcome could not be read"));
      break;
    }
    Session->Match = *Match;
    Session->Connected[0] = ToHost;
    Session->StartThread();
    return Session;
  }
  Reporter.Report(ErrorDetail::CreateError(
      ErrorCode::NET_LOBBY_FAILED,
      fmt::format("the host at {}:{} didn't start a match with us", Address,
                  Port)));
  return nullptr;
}

void NetSession::StartThread() {
  NetBus.Subscribe<SendBundleEvent>([this](const SendBundleEvent& Event) {
    SendBundle(Event.Bundle);
  });
  Thread = std::thread([this]() { Run(); });
}

void NetSession::Run() {
  while (!Stopping) {
    OutgoingQueue.Dispatch();
    ENetEvent Event;
    while (enet_host_service(Host, &Event, kServiceMs) > 0) {
      if (Event.type == ENET_EVENT_TYPE_RECEIVE) {
        const std::vector<uint8_t> Message(
            Event.packet->data, Event.packet->data + Event.packet->dataLength);
        enet_packet_destroy(Event.packet);
        Receive(Event.peer, Message);
      } else if (Event.type == ENET_EVENT_TYPE_DISCONNECT) {
        Left(PeerOf(Event.peer));
      } else if (Event.type == ENET_EVENT_TYPE_CONNECT) {
        // the match has started: no one else can join it
        NamePeer(Event.peer, -1);
        enet_peer_disconnect_now(Event.peer, 0);
      }
    }
  }
}

void NetSession::Receive(ENetPeer* From, const std::vector<uint8_t>& Message) {
  size_t Offset = 1;
  if (!Message.empty() && Message[0] == kBundle) {
    std::optional<TickBundle> Bundle =
        CommandCodec::DecodeBundle(Message, &Offset);
    if (Bundle && Offset == Message.size()) {
      if (IsHost) {
        // a machine speaks only for itself
        Bundle->Peer = PeerOf(From);
        SendBundle(*Bundle);
      }
      IncomingQueue.Enqueue(std::move(*Bundle));
      return;
    }
  } else if (Message.size() == 2 && Message[0] == kPeerLeft && !IsHost) {
    IncomingQueue.Enqueue(PeerLeftEvent{Message[1]});
    return;
  }
  Reporter.Report(ErrorDetail::CreateError(
      ErrorCode::NET_BAD_MESSAGE,
      fmt::format("{} bytes from machine {}", Message.size(), PeerOf(From))));
}

void NetSession::Send(ENetPeer* To, const std::vector<uint8_t>& Message) {
  ENetPacket* Packet = enet_packet_create(Message.data(), Message.size(),
                                          ENET_PACKET_FLAG_RELIABLE);
  if (enet_peer_send(To, 0, Packet) != 0) {
    enet_packet_destroy(Packet);
  }
}

// to every machine this one is connected to but the bundle's own
void NetSession::SendBundle(const TickBundle& Bundle) {
  std::vector<uint8_t> Message{kBundle};
  CommandCodec::EncodeBundle(Bundle, &Message);
  for (auto& [Index, Peer] : Connected) {
    if (Index != Bundle.Peer) {
      Send(Peer, Message);
    }
  }
}

void NetSession::Left(int Peer) {
  if (Connected.erase(Peer) == 0) {
    return;
  }
  IncomingQueue.Enqueue(PeerLeftEvent{Peer});
  if (IsHost) {
    for (auto& [Index, Other] : Connected) {
      Send(Other, {kPeerLeft, static_cast<uint8_t>(Peer)});
    }
  }
}
