// Copyright (c) 2026 Henry Frodsham
// ENet is MIT licensed, see EnetLicense.txt
#include "net/NetSession.h"

#include <enet/enet.h>
#include <fmt/format.h>

#include <algorithm>
#include <cstdint>
#include <memory>
#include <random>
#include <string>
#include <utility>
#include <vector>

#include "input/PlayerNumbering.h"
#include "net/CommandCodec.h"

namespace {
// the first byte of every message
enum MessageType : uint8_t {
  kWelcome = 1,
  kBundle = 2,
  kPeerLeft = 3,
  kStatus = 4,
  kSeatsWanted = 5,
  kSeats = 6,
  kLobbySeats = 7,
  kRoster = 8,
  kTerms = 9
};

constexpr size_t kChannels = 1;
constexpr size_t kMaxPeers = 16;
// how long one wait for the network lasts, in ms. short, so the thread sees
// what the other threads have queued soon after it is queued
constexpr enet_uint32 kServiceMs = 1;
// a peer not yet numbered, or turned away
constexpr int kNoPeer = -1;

int PeerOf(const ENetPeer* Peer) {
  return static_cast<int>(reinterpret_cast<intptr_t>(Peer->data));
}
void NamePeer(ENetPeer* Peer, int Index) {
  Peer->data = reinterpret_cast<void*>(static_cast<intptr_t>(Index));
}
}  // namespace

NetSession::NetSession(EventQueue* Lobby) : LobbyQueue(Lobby) {}

NetSession::~NetSession() {
  if (Thread.joinable()) {
    Stopping = true;
    Thread.join();
  }
  if (Host != nullptr) {
    // a goodbye to everyone still connected, lobby or match, so they hear at
    // once rather than when they time out
    for (size_t Index = 0; Index < Host->peerCount; ++Index) {
      if (Host->peers[Index].state == ENET_PEER_STATE_CONNECTED) {
        enet_peer_disconnect_now(&Host->peers[Index], 0);
      }
    }
    enet_host_flush(Host);
    enet_host_destroy(Host);
  }
  Advertiser.reset();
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

std::unique_ptr<NetSession> NetSession::Listen(
    uint16_t Port, int Machines, EventQueue* Lobby,
    const std::optional<LanAdvert>& Advert) {
  std::unique_ptr<NetSession> Session(new NetSession(Lobby));
  if (Machines < 2 || static_cast<size_t>(Machines) > kMaxPeers) {
    Session->Reporter.Report(ErrorDetail::CreateError(
        ErrorCode::NET_LOBBY_FAILED,
        fmt::format("a match is 2 to {} machines, not {}", kMaxPeers,
                    Machines)));
    return nullptr;
  }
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
  Session->MostMachines = Machines;
  if (Advert) {
    // shared, so a second host on this machine can answer on the same port
    Session->Advertiser = LanSocket::Open(Advert->DiscoveryPort, true);
    if (!Session->Advertiser) {
      Session->Reporter.Report(ErrorDetail::CreateError(
          ErrorCode::NET_DISCOVERY_FAILED,
          fmt::format("could not answer LAN browsers on port {}",
                      Advert->DiscoveryPort)));
    }
    std::random_device Random;
    Session->Advert.Id = Random();
    Session->Advert.Port = Session->Port();
    Session->Advert.Name = Advert->Name;
  }
  Session->At = Stage::Waiting;
  Session->Reporter.Report(ErrorDetail::CreateError(
      ErrorCode::NET_LOBBY_PROGRESS,
      fmt::format("waiting on port {} for up to {} more machines",
                  Session->Port(), Machines - 1)));
  Session->PostStatus();
  Session->StartThread();
  return Session;
}

std::unique_ptr<NetSession> NetSession::Join(
    const std::string& Address, uint16_t Port, EventQueue* Lobby,
    std::chrono::milliseconds ConnectTimeout) {
  std::unique_ptr<NetSession> Session(new NetSession(Lobby));
  if (!Session->StartEnet()) {
    return nullptr;
  }
  Session->Host = enet_host_create(nullptr, 1, kChannels, 0, 0);
  ENetAddress HostAddress;
  if (Session->Host == nullptr ||
      enet_address_set_host(&HostAddress, Address.c_str()) != 0) {
    Session->Reporter.Report(ErrorDetail::CreateError(
        ErrorCode::NET_START_FAILED,
        fmt::format("could not find the host {}", Address)));
    return nullptr;
  }
  HostAddress.port = Port;
  ENetPeer* ToHost =
      enet_host_connect(Session->Host, &HostAddress, kChannels, 0);
  if (ToHost == nullptr) {
    Session->Reporter.Report(ErrorDetail::CreateError(
        ErrorCode::NET_START_FAILED,
        fmt::format("could not connect to {}:{}", Address, Port)));
    return nullptr;
  }
  NamePeer(ToHost, 0);
  Session->Connected[0] = ToHost;
  Session->ConnectDeadline = std::chrono::steady_clock::now() + ConnectTimeout;
  Session->Reporter.Report(ErrorDetail::CreateError(
      ErrorCode::NET_LOBBY_PROGRESS,
      fmt::format("joining {}:{}", Address, Port)));
  Session->StartThread();
  return Session;
}

uint16_t NetSession::Port() const {
  return Host == nullptr ? 0 : Host->address.port;
}

uint16_t NetSession::DiscoveryPort() const {
  return Advertiser ? Advertiser->Port() : 0;
}

void NetSession::StartThread() {
  NetBus.Subscribe<SendBundleEvent>([this](const SendBundleEvent& Event) {
    SendBundle(Event.Bundle);
  });
  NetBus.Subscribe<SeatsEvent>([this](const SeatsEvent& Event) {
    if (IsHost && At == Stage::Seating) {
      Match.Seed = Event.Terms.Seed;
      Match.Subdivisions = Event.Terms.Subdivisions;
      Match.Radius = Event.Terms.Radius;
      TakeSeats(0, Event.Seats);
    } else if (!IsHost && At == Stage::Waiting) {
      Send(Connected[0], {kSeats, static_cast<uint8_t>(Event.Seats)});
    }
  });
  NetBus.Subscribe<LocalSeatsEvent>([this](const LocalSeatsEvent& Event) {
    LocalSeats = Event.Seats;
    if (At != Stage::Waiting) {
      return;
    }
    if (IsHost) {
      PostRoster();
    } else {
      SendSeats();
    }
  });
  NetBus.Subscribe<StartMatchRequestEvent>(
      [this](const StartMatchRequestEvent&) {
        if (IsHost && At == Stage::Waiting && !Guests.empty()) {
          AskForSeats();
        }
      });
  NetBus.Subscribe<LobbyTermsEvent>([this](const LobbyTermsEvent& Event) {
    if (!IsHost || At != Stage::Waiting) {
      return;
    }
    Match.Seed = Event.Terms.Seed;
    Match.Subdivisions = Event.Terms.Subdivisions;
    Match.Radius = Event.Terms.Radius;
    HasTerms = true;
    for (ENetPeer* Guest : Guests) {
      SendTerms(Guest);
    }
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
        OnDisconnect(Event.peer);
      } else if (Event.type == ENET_EVENT_TYPE_CONNECT) {
        OnConnect(Event.peer);
      }
    }
    if (At == Stage::Connecting &&
        std::chrono::steady_clock::now() >= ConnectDeadline) {
      EndLobby("the host didn't answer");
    }
    if (Advertiser) {
      AnswerProbes();
    }
  }
}

// probes are read whatever the stage, so none pile up for later, but only
// answered while machines can still join
void NetSession::AnswerProbes() {
  while (std::optional<LanSocket::Datagram> Probe = Advertiser->Receive()) {
    if (At != Stage::Waiting || !IsLanProbe(Probe->Bytes)) {
      continue;
    }
    Advert.Joined = static_cast<uint8_t>(Guests.size() + 1);
    Advert.Machines = static_cast<uint8_t>(MostMachines);
    Advertiser->Send(Probe->From, Probe->FromPort, EncodeLanReply(Advert));
  }
}

void NetSession::OnConnect(ENetPeer* Peer) {
  if (!IsHost) {
    At = Stage::Waiting;  // the host's status follows
    SendSeats();
    return;
  }
  if (At != Stage::Waiting ||
      static_cast<int>(Guests.size()) + 1 >= MostMachines) {
    // the match is full, or has started: no one else can join it
    NamePeer(Peer, kNoPeer);
    enet_peer_disconnect_now(Peer, 0);
    return;
  }
  NamePeer(Peer, kNoPeer);
  Guests.push_back(Peer);
  Reporter.Report(ErrorDetail::CreateError(
      ErrorCode::NET_LOBBY_PROGRESS,
      fmt::format("{} of up to {} machines are in", Guests.size() + 1,
                  MostMachines)));
  PostStatus();
  if (HasTerms) {
    SendTerms(Peer);
  }
  PostRoster();
}

void NetSession::OnDisconnect(ENetPeer* Peer) {
  if (At == Stage::Playing) {
    Left(PeerOf(Peer));
    return;
  }
  if (!IsHost) {
    if (At != Stage::Ended) {
      EndLobby(At == Stage::Connecting ? "the host couldn't be reached"
                                       : "the host closed the lobby");
    }
    return;
  }
  const auto Found = std::find(Guests.begin(), Guests.end(), Peer);
  if (Found == Guests.end()) {
    return;  // one turned away
  }
  // the rest keep their places, and the host has to start again
  Guests.erase(Found);
  GuestSeats.erase(Peer);
  At = Stage::Waiting;
  SeatsOf.clear();
  for (ENetPeer* Guest : Guests) {
    NamePeer(Guest, kNoPeer);
  }
  PostStatus();
  PostRoster();
}

void NetSession::PostStatus() {
  const LobbyStatusEvent Status{static_cast<int>(Guests.size()) + 1,
                                MostMachines};
  LobbyQueue->Enqueue(LobbyStatusEvent(Status));
  for (ENetPeer* Guest : Guests) {
    Send(Guest, {kStatus, static_cast<uint8_t>(Status.Joined),
                 static_cast<uint8_t>(Status.Machines)});
  }
}

void NetSession::PostRoster() {
  LobbyRosterEvent Roster;
  for (const LobbySeat& Seat : LocalSeats) {
    Roster.Seats.push_back(LobbySeat{0, Seat.Controller});
  }
  for (size_t Index = 0; Index < Guests.size(); ++Index) {
    for (bool Controller : GuestSeats[Guests[Index]]) {
      Roster.Seats.push_back(
          LobbySeat{static_cast<int>(Index) + 1, Controller});
    }
  }
  std::vector<uint8_t> Message{kRoster,
                               static_cast<uint8_t>(Roster.Seats.size())};
  for (const LobbySeat& Seat : Roster.Seats) {
    Message.push_back(static_cast<uint8_t>(Seat.Machine));
    Message.push_back(Seat.Controller ? 1 : 0);
  }
  for (ENetPeer* Guest : Guests) {
    Send(Guest, Message);
  }
  LobbyQueue->Enqueue(std::move(Roster));
}

void NetSession::SendSeats() {
  const auto Host = Connected.find(0);
  if (Host == Connected.end()) {
    return;
  }
  std::vector<uint8_t> Message{kLobbySeats,
                               static_cast<uint8_t>(LocalSeats.size())};
  for (const LobbySeat& Seat : LocalSeats) {
    Message.push_back(Seat.Controller ? 1 : 0);
  }
  Send(Host->second, Message);
}

void NetSession::SendTerms(ENetPeer* To) {
  std::vector<uint8_t> Message{kTerms};
  CommandCodec::EncodeMatch(Match, &Message);
  Send(To, Message);
}

void NetSession::AskForSeats() {
  At = Stage::Seating;
  Match.Peers = static_cast<int>(Guests.size()) + 1;
  SeatsOf.clear();
  for (size_t Index = 0; Index < Guests.size(); ++Index) {
    NamePeer(Guests[Index], static_cast<int>(Index) + 1);
    Send(Guests[Index], {kSeatsWanted});
  }
  LobbyQueue->Enqueue(SeatsWantedEvent{});
}

void NetSession::TakeSeats(int Peer, int Seats) {
  SeatsOf[Peer] = Seats;
  if (static_cast<int>(SeatsOf.size()) == Match.Peers) {
    StartMatch();
  }
}

void NetSession::StartMatch() {
  std::vector<int> Seats;
  for (const auto& [Peer, Count] : SeatsOf) {
    Seats.push_back(Count);
  }
  const std::vector<int> Firsts = FirstPlayerIds(Seats);
  for (size_t Index = 0; Index < Guests.size(); ++Index) {
    const int Peer = static_cast<int>(Index) + 1;
    MatchSettings Theirs = Match;
    Theirs.LocalPeer = Peer;
    Theirs.FirstPlayerId = Firsts[Peer];
    std::vector<uint8_t> Welcome{kWelcome};
    CommandCodec::EncodeMatch(Theirs, &Welcome);
    Send(Guests[Index], Welcome);
    Connected[Peer] = Guests[Index];
  }
  Guests.clear();
  Match.LocalPeer = 0;
  Match.FirstPlayerId = Firsts[0];
  At = Stage::Playing;
  LobbyQueue->Enqueue(MatchStartedEvent{Match});
}

void NetSession::EndLobby(const std::string& Why) {
  At = Stage::Ended;
  Reporter.Report(ErrorDetail::CreateError(ErrorCode::NET_LOBBY_FAILED, Why));
  LobbyQueue->Enqueue(LobbyEndedEvent{Why});
}

void NetSession::Receive(ENetPeer* From, const std::vector<uint8_t>& Message) {
  const uint8_t Type = Message.empty() ? 0 : Message[0];
  size_t Offset = 1;
  if (Type == kBundle && At == Stage::Playing) {
    std::optional<TickBundle> Bundle =
        CommandCodec::DecodeBundle(Message, &Offset);
    if (Bundle && Offset == Message.size()) {
      if (IsHost) {
        // a machine speaks only for itself
        Bundle->Peer = PeerOf(From);
        SendBundle(*Bundle);
        uint64_t& Until = RelayedUntil[Bundle->Peer];
        Until = std::max(Until, Bundle->Tick + 1);
      }
      IncomingQueue.Enqueue(std::move(*Bundle));
      return;
    }
  } else if (Type == kPeerLeft && Message.size() == 10 && !IsHost) {
    uint64_t Tick = 0;
    for (int Byte = 0; Byte < 8; ++Byte) {
      Tick |= static_cast<uint64_t>(Message[2 + Byte]) << (Byte * 8);
    }
    IncomingQueue.Enqueue(PeerLeftEvent{Message[1], Tick});
    return;
  } else if (Type == kStatus && Message.size() == 3 && !IsHost) {
    LobbyQueue->Enqueue(LobbyStatusEvent{Message[1], Message[2]});
    return;
  } else if (Type == kLobbySeats && IsHost && Message.size() >= 2 &&
             Message.size() == 2u + Message[1] &&
             Message[1] <= kSeatsPerPeer) {
    // seats from a machine not in the lobby, or once it is over, are dropped
    if (At == Stage::Waiting &&
        std::find(Guests.begin(), Guests.end(), From) != Guests.end()) {
      std::vector<bool>& Seats = GuestSeats[From];
      Seats.clear();
      for (size_t Byte = 2; Byte < Message.size(); ++Byte) {
        Seats.push_back(Message[Byte] != 0);
      }
      PostRoster();
    }
    return;
  } else if (Type == kRoster && !IsHost && Message.size() >= 2 &&
             Message.size() == 2u + 2u * Message[1]) {
    LobbyRosterEvent Roster;
    for (size_t Byte = 2; Byte < Message.size(); Byte += 2) {
      Roster.Seats.push_back(LobbySeat{Message[Byte], Message[Byte + 1] != 0});
    }
    LobbyQueue->Enqueue(std::move(Roster));
    return;
  } else if (Type == kTerms && !IsHost) {
    std::optional<MatchSettings> Terms =
        CommandCodec::DecodeMatch(Message, &Offset);
    if (Terms && Offset == Message.size()) {
      LobbyQueue->Enqueue(LobbyTermsEvent{*Terms});
      return;
    }
  } else if (Type == kSeatsWanted && !IsHost) {
    LobbyQueue->Enqueue(SeatsWantedEvent{});
    return;
  } else if (Type == kSeats && Message.size() == 2 && IsHost) {
    // a late answer to a round a guest leaving cut short is dropped: the
    // next round asks again
    if (At == Stage::Seating && Message[1] >= 1 &&
        Message[1] <= kSeatsPerPeer && PeerOf(From) != kNoPeer) {
      TakeSeats(PeerOf(From), Message[1]);
    }
    return;
  } else if (Type == kWelcome && !IsHost && At == Stage::Waiting) {
    std::optional<MatchSettings> Settings =
        CommandCodec::DecodeMatch(Message, &Offset);
    if (Settings) {
      Match = *Settings;
      At = Stage::Playing;
      LobbyQueue->Enqueue(MatchStartedEvent{Match});
      return;
    }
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

// on the host, after every bundle it relayed from Peer: one channel, in order
void NetSession::Left(int Peer) {
  if (Connected.erase(Peer) == 0) {
    return;
  }
  const uint64_t From = IsHost ? RelayedUntil[Peer] : 0;
  IncomingQueue.Enqueue(PeerLeftEvent{Peer, From});
  if (IsHost) {
    std::vector<uint8_t> Message{kPeerLeft, static_cast<uint8_t>(Peer)};
    for (int Byte = 0; Byte < 8; ++Byte) {
      Message.push_back(static_cast<uint8_t>(From >> (Byte * 8)));
    }
    for (auto& [Index, Other] : Connected) {
      Send(Other, Message);
    }
  }
}
