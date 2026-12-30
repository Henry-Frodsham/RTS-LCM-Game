// Copyright (c) 2026 Henry Frodsham
#pragma once

// how much game time one tick of the simulation covers. every tick is this
// long, whatever the frame rate, so the same commands on the same ticks always
// give the same result - which a replay, a test and a lockstep peer all rely
// on. 20 ticks a second is plenty for an RTS; the render side draws as often
// as it likes in between
constexpr float kSimTickSeconds = 0.05f;
