// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>

// the sweep's random numbers (--fuzz): splitmix64, so a seed means the same
// run on every platform and compiler, which the standard library's
// distributions don't promise
class FuzzRandom {
 public:
  explicit FuzzRandom(uint64_t Seed) : State(Seed * kStep + 0x1234567ull) {}

  uint64_t Next() {
    State += kStep;
    uint64_t Z = State;
    Z = (Z ^ (Z >> 30)) * 0xBF58476D1CE4E5B9ull;
    Z = (Z ^ (Z >> 27)) * 0x94D049BB133111EBull;
    return Z ^ (Z >> 31);
  }

  // 0 to Below - 1, or 0 for no range
  uint32_t Roll(uint32_t Below) {
    return Below == 0 ? 0 : static_cast<uint32_t>(Next() % Below);
  }

 private:
  static constexpr uint64_t kStep = 0x9E3779B97F4A7C15ull;
  uint64_t State;
};
