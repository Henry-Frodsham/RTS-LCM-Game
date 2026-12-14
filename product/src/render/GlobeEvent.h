// Copyright (c) 2026 Henry Frodsham
#pragma once

#include <cstdint>

struct ChangeGlobeVisibilityEvent {
  bool Visible;
  explicit ChangeGlobeVisibilityEvent(bool Vis) : Visible(Vis) {}
};

// build the world. the globe is not made at startup - the settings behind it
// are still being edited then - so it is asked for once, when the game is
// actually being entered, and the state that asks watches the progress rather
// than waiting on it
struct GenerateGlobeEvent {};

// colours the globe by how rich its ground is in the deposit at Deposit in
// the globe's list (Globe::GetDeposits), or back to its biomes' colours for
// -1 or an index there is none at
struct SetLensEvent {
  int32_t Deposit = -1;
  explicit SetLensEvent(int32_t Which = -1) : Deposit(Which) {}
};

// the globe has finished building and everything that was sized against it -
// the cameras' clip planes and orbit distances - is holding measurements taken
// when there was no globe to measure
struct GlobeGeneratedEvent {};
