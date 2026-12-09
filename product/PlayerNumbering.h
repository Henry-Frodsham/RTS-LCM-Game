// Copyright (c) 2026 Henry Frodsham
#pragma once

// a match's player ids are unique across every machine in it: the machine
// that is peer P plays its seats as P * kSeatsPerPeer + 1 onwards, in seat
// order. offline, and on the host (peer 0), that is 1, 2, 3...
inline constexpr int kSeatsPerPeer = 8;

// which peer this machine is. set once by main, before the seats and
// instances that read it are made, so no lock is needed
void SetLocalPeer(int Peer);
int LocalPeer();

// the player id of this machine's first seat, the keyboard and mouse
inline int FirstLocalPlayerId() { return LocalPeer() * kSeatsPerPeer + 1; }
