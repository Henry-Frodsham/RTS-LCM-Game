// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include "engine/render/RenderTimings.h"

// the elapsed time itself varies, so these check what doesn't: that it is
// added, never subtracted, and that nothing is touched but the total given

TEST_CASE("RenderTimings - starts at zero") {
  const RenderTimings Timings;
  CHECK_EQ(Timings.QueueMs, 0.0);
  CHECK_EQ(Timings.UiUpdateMs, 0.0);
  CHECK_EQ(Timings.UiRenderMs, 0.0);
  CHECK_EQ(Timings.UiDraws, 0);
  CHECK_EQ(Timings.TotalMs, 0.0);
}

TEST_CASE("ScopedAddMs - adds a non negative time on leaving the scope") {
  RenderTimings Timings;
  {
    ScopedAddMs Timer(&Timings.UiUpdateMs);
    CHECK_EQ(Timings.UiUpdateMs, 0.0);
  }
  CHECK_GE(Timings.UiUpdateMs, 0.0);
  CHECK_EQ(Timings.UiRenderMs, 0.0);
}

TEST_CASE("ScopedAddMs - adds to what is already there") {
  double Total = 5.0;
  { ScopedAddMs Timer(&Total); }
  CHECK_GE(Total, 5.0);
}

TEST_CASE("ScopedAddMs - scopes in turn each add to the same total") {
  double Total = 0.0;
  { ScopedAddMs Timer(&Total); }
  const double First = Total;
  { ScopedAddMs Timer(&Total); }
  CHECK_GE(Total, First);
}
