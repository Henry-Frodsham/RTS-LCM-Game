// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <functional>

// how much game time one tick of the simulation covers. every tick is this
// long, whatever the frame rate, so the same commands on the same ticks always
// give the same result - which a replay, a test and a lockstep peer all rely
// on. 20 ticks a second is plenty for an RTS; the render side draws as often
// as it likes in between
constexpr float kSimTickSeconds = 0.05f;

// the most ticks one frame may run. a frame that took longer than this many
// ticks (a hitch, a debugger break, the globe being built) drops the rest
// rather than running them all at once, which would make the next frame
// longer still and never catch up
constexpr int kMaxSimTicksPerFrame = 5;

// turns the frames' variable lengths into a whole number of fixed ticks.
// whatever is left over, less than a tick, waits for the next frame
class SimClock {
 public:
  // adds one frame's time and returns how many ticks are due, at most
  // kMaxSimTicksPerFrame. a negative or non-finite frame time adds nothing
  int Advance(float FrameSeconds);

  // gives back ticks Advance made due that couldn't run (a lockstep match
  // waiting on another machine), so later frames catch up on them. the
  // backlog is capped at kMaxSimTicksPerFrame ticks, as Advance's is
  void Refund(int Ticks);

  // how far into the next tick the clock has got, from 0 up to 1, which it
  // stays at while refunded ticks are owed. the render side draws units this
  // far between the last two ticks' positions (TickPositions)
  float Alpha() const;

 private:
  // time not yet given to a tick. a double, so a long session doesn't lose
  // the small frame times of a fast renderer to rounding
  double Accumulated = 0.0;
};

// seconds on a steady clock, for RunTicks to time itself by
double SteadySeconds();

// runs up to Ticks ticks, one Step each, and returns how many ran. it stops
// early when Step returns false (a lockstep match waiting on another machine)
// or once the ticks have taken longer than the game time they cover, as told
// by Now: a simulation that can't keep up then runs one tick per batch and the
// game slows down, rather than each batch running more ticks than the last
// and leaving the units further behind. at least one tick is tried
int RunTicks(int Ticks, const std::function<bool()>& Step,
             const std::function<double()>& Now = SteadySeconds);
