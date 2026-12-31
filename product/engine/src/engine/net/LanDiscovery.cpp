// Copyright (c) 2026 Henry Frodsham
// ENet is MIT licensed, see EnetLicense.txt
#include "engine/net/LanDiscovery.h"

#include <enet/enet.h>
#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace {
// the start of every discovery datagram: a tag, the protocol, and its kind
constexpr std::array<uint8_t, 4> kMagic{'L', 'A', 'N', 'G'};
constexpr uint8_t kProbe = 1;
constexpr uint8_t kReply = 2;
constexpr size_t kHeader = kMagic.size() + 2;
// Id, Port, Joined, Machines and the name's length
constexpr size_t kReplyFixed = kHeader + 4 + 2 + 1 + 1 + 1;
// bigger than any datagram this sends, so a bigger one is someone else's
constexpr size_t kLargestDatagram = 256;

std::vector<uint8_t> Header(uint8_t Kind) {
  std::vector<uint8_t> Bytes(kMagic.begin(), kMagic.end());
  Bytes.push_back(kLanProtocol);
  Bytes.push_back(Kind);
  return Bytes;
}

bool HasHeader(const std::vector<uint8_t>& Bytes, uint8_t Kind) {
  return Bytes.size() >= kHeader &&
         std::equal(kMagic.begin(), kMagic.end(), Bytes.begin()) &&
         Bytes[kMagic.size()] == kLanProtocol &&
         Bytes[kMagic.size() + 1] == Kind;
}

ENetSocket AsSocket(intptr_t Handle) { return static_cast<ENetSocket>(Handle); }
}  // namespace

std::vector<uint8_t> EncodeLanProbe(const std::string& Game) {
  std::vector<uint8_t> Bytes = Header(kProbe);
  Bytes.insert(Bytes.end(), Game.begin(), Game.end());
  return Bytes;
}

bool IsLanProbe(const std::vector<uint8_t>& Bytes, const std::string& Game) {
  return Bytes == EncodeLanProbe(Game);
}

std::vector<uint8_t> EncodeLanReply(const LanReply& Reply) {
  size_t NameLength = std::min(Reply.Name.size(), kLanNameMax);
  // back off a UTF-8 continuation byte, so no character is cut in half
  while (NameLength > 0 && NameLength < Reply.Name.size() &&
         (static_cast<uint8_t>(Reply.Name[NameLength]) & 0xC0) == 0x80) {
    --NameLength;
  }
  std::vector<uint8_t> Bytes = Header(kReply);
  for (int Byte = 0; Byte < 4; ++Byte) {
    Bytes.push_back(static_cast<uint8_t>(Reply.Id >> (Byte * 8)));
  }
  Bytes.push_back(static_cast<uint8_t>(Reply.Port));
  Bytes.push_back(static_cast<uint8_t>(Reply.Port >> 8));
  Bytes.push_back(Reply.Joined);
  Bytes.push_back(Reply.Machines);
  Bytes.push_back(static_cast<uint8_t>(NameLength));
  Bytes.insert(Bytes.end(), Reply.Name.begin(),
               Reply.Name.begin() + NameLength);
  return Bytes;
}

std::optional<LanReply> DecodeLanReply(const std::vector<uint8_t>& Bytes) {
  if (!HasHeader(Bytes, kReply) || Bytes.size() < kReplyFixed) {
    return std::nullopt;
  }
  const size_t NameLength = Bytes[kReplyFixed - 1];
  if (NameLength > kLanNameMax || Bytes.size() != kReplyFixed + NameLength) {
    return std::nullopt;
  }
  LanReply Reply;
  size_t At = kHeader;
  for (int Byte = 0; Byte < 4; ++Byte) {
    Reply.Id |= static_cast<uint32_t>(Bytes[At++]) << (Byte * 8);
  }
  Reply.Port = static_cast<uint16_t>(Bytes[At] | (Bytes[At + 1] << 8));
  At += 2;
  Reply.Joined = Bytes[At++];
  Reply.Machines = Bytes[At++];
  ++At;  // the name's length
  Reply.Name.assign(Bytes.begin() + At, Bytes.end());
  return Reply;
}

std::string LanGameLine(const LanGame& Game) {
  const LanReply& Host = Game.Host;
  const std::string& Name = Host.Name.empty() ? Game.Address : Host.Name;
  if (Host.Joined >= Host.Machines) {
    return fmt::format("{}   full", Name);
  }
  return fmt::format("{}   {} of {} machines", Name, Host.Joined,
                     Host.Machines);
}

LanGameList::LanGameList(std::chrono::milliseconds HowLong)
    : Patience(HowLong) {}

bool LanGameList::Heard(const LanReply& Reply, const std::string& Address,
                        Clock::time_point Now) {
  for (size_t Index = 0; Index < Listed.size(); ++Index) {
    LanReply& Known = Listed[Index].Host;
    if (Known.Id != Reply.Id) {
      continue;
    }
    LastHeard[Index] = Now;
    const bool Changed = Known.Port != Reply.Port ||
                         Known.Joined != Reply.Joined ||
                         Known.Machines != Reply.Machines ||
                         Known.Name != Reply.Name;
    Known = Reply;
    return Changed;
  }
  Listed.push_back(LanGame{Reply, Address});
  LastHeard.push_back(Now);
  return true;
}

bool LanGameList::Forget(Clock::time_point Now) {
  bool Forgot = false;
  for (size_t Index = Listed.size(); Index-- > 0;) {
    if (Now - LastHeard[Index] > Patience) {
      Listed.erase(Listed.begin() + Index);
      LastHeard.erase(LastHeard.begin() + Index);
      Forgot = true;
    }
  }
  return Forgot;
}

std::unique_ptr<LanSocket> LanSocket::Open(uint16_t Port, bool Shared) {
  const ENetSocket Socket = enet_socket_create(ENET_SOCKET_TYPE_DATAGRAM);
  if (Socket == ENET_SOCKET_NULL) {
    return nullptr;
  }
  ENetAddress Address;
  Address.host = ENET_HOST_ANY;
  Address.port = Port;
  if (enet_socket_set_option(Socket, ENET_SOCKOPT_NONBLOCK, 1) != 0 ||
      enet_socket_set_option(Socket, ENET_SOCKOPT_BROADCAST, 1) != 0 ||
      (Shared &&
       enet_socket_set_option(Socket, ENET_SOCKOPT_REUSEADDR, 1) != 0) ||
      enet_socket_bind(Socket, &Address) != 0) {
    enet_socket_destroy(Socket);
    return nullptr;
  }
  return std::unique_ptr<LanSocket>(
      new LanSocket(static_cast<intptr_t>(Socket)));
}

LanSocket::~LanSocket() { enet_socket_destroy(AsSocket(Handle)); }

uint16_t LanSocket::Port() const {
  ENetAddress Address;
  if (enet_socket_get_address(AsSocket(Handle), &Address) != 0) {
    return 0;
  }
  return Address.port;
}

bool LanSocket::Send(const std::string& To, uint16_t ToPort,
                     const std::vector<uint8_t>& Bytes) {
  ENetAddress Address;
  if (enet_address_set_host_ip(&Address, To.c_str()) != 0) {
    return false;
  }
  Address.port = ToPort;
  ENetBuffer Buffer;
  Buffer.data = const_cast<uint8_t*>(Bytes.data());
  Buffer.dataLength = Bytes.size();
  return enet_socket_send(AsSocket(Handle), &Address, &Buffer, 1) ==
         static_cast<int>(Bytes.size());
}

std::optional<LanSocket::Datagram> LanSocket::Receive() {
  std::array<uint8_t, kLargestDatagram> Space;
  ENetBuffer Buffer;
  Buffer.data = Space.data();
  Buffer.dataLength = Space.size();
  ENetAddress From;
  int Got = 0;
  // -2 is a datagram too big for Space: not this game's, so the next one
  while ((Got = enet_socket_receive(AsSocket(Handle), &From, &Buffer, 1)) ==
         -2) {
    continue;
  }
  if (Got <= 0) {
    return std::nullopt;
  }
  Datagram Received;
  Received.Bytes.assign(Space.begin(), Space.begin() + Got);
  std::array<char, 64> Dots{};
  enet_address_get_host_ip(&From, Dots.data(), Dots.size());
  Received.From = Dots.data();
  Received.FromPort = From.port;
  return Received;
}

void LanSocket::Wait(std::chrono::milliseconds Timeout) {
  enet_uint32 Condition = ENET_SOCKET_WAIT_RECEIVE;
  enet_socket_wait(AsSocket(Handle), &Condition,
                   static_cast<enet_uint32>(Timeout.count()));
}
