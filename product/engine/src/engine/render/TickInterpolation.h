// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <algorithm>

#include "engine/core/SimMath.h"

// where one unit stood at the end of the last two simulation ticks, so the
// render side can draw it in between them. the simulation runs at 20 ticks a
// second (kSimTickSeconds) and only says where a unit is when a tick moves
// it; drawn straight from that, a walking unit jumps 20 times a second.
//
// the render side draws a tick behind the simulation: between the tick before
// last (Previous) and the last one (Current), by how far the clock has got
// into the next tick. that costs one tick of delay, and in return everything
// drawn is a position the simulation really reached.
//
// a position sent during a tick lands in Latest, and only becomes Current
// once the simulation says the tick has ended (SimTickEndedEvent), so a unit
// that is told nothing in a tick settles where it is rather than being drawn
// part way along a step it has already finished
struct TickPositions {
  Vec3 Previous;
  Vec3 Current;
  Vec3 Latest;

  TickPositions() = default;
  // a new unit, standing still where it was made
  explicit TickPositions(const Vec3& At)
      : Previous(At), Current(At), Latest(At) {}

  // where the simulation put the unit in the tick under way
  void MoveTo(const Vec3& Position) { Latest = Position; }

  // the tick under way has ended: the last tick becomes the one before it
  void EndTick() {
    Previous = Current;
    Current = Latest;
  }

  // nothing has moved it for two ticks, so At is the same at any Alpha
  bool Still() const { return Previous == Current && Current == Latest; }

  // where to draw the unit, Alpha of the way (0-1, clamped) from the tick
  // before last to the last one
  Vec3 At(float Alpha) const {
    const float T = std::clamp(Alpha, 0.f, 1.f);
    return Previous + (Current - Previous) * T;
  }
};
