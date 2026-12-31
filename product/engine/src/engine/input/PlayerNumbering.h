// Copyright (c) 2026 Henry Frodsham
#pragma once

// the most seats one machine plays
inline constexpr int kSeatsPerPeer = 8;

// a seat has two numbers. its local number, Index + 1 (the keyboard and mouse
// is 1), is fixed from launch: instances, overlays, menus and per player
// config files key on it. its player id in the simulation is fixed when the
// game starts, once every machine's seats are known: FirstPlayerId + Index,
// with the host's seats first and then each machine's in peer order
// (MatchSettings::FirstPlayerId). offline the two are the same
inline constexpr int kOfflineFirstPlayerId = 1;
