// Copyright (c) 2026 Henry Frodsham
#pragma once

// the thread number of a UI built in a test. the tests share one
// RenderSystem, and a UI names its overlay and every element by its thread
// number, so two tests given the same number would add the same names twice.
// every test takes its number from here, counting up from well clear of the
// numbers tests give by hand
inline int NextTestThread() {
  static int Next = 100000;
  return Next++;
}
