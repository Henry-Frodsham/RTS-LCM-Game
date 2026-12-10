// Copyright (c) 2026 Henry Frodsham
#pragma once
#include "sim/Globe.h"

// one globe for every test that needs a real one. building it is the slow
// part, and no test changes it, so it is built on first use and kept for
// the rest of the run
inline const Globe& TestGlobe() {
  static const Globe* Built = [] {
    Globe* G = new Globe();
    G->Generate(3, 1234);
    return G;
  }();
  return *Built;
}
