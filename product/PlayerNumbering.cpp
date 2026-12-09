// Copyright (c) 2026 Henry Frodsham
#include "PlayerNumbering.h"

namespace {
int Peer = 0;
}  // namespace

void SetLocalPeer(int NewPeer) { Peer = NewPeer; }

int LocalPeer() { return Peer; }
