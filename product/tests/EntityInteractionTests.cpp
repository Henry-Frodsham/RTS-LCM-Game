// Copyright (c) 2025 Henry Frodsham
#include <doctest/doctest.h>

#include "sim/EntityInteractionEvaluator.h"
#include "sim/MatrixableInteractionEvent.h"

TEST_CASE("basic matrixable interaction") {
  EntityInteractionEvaluator TestEvaluator = EntityInteractionEvaluator();
  float TestDefenderHP = 10;
  float TestAttackPower = 5;
  TestEvaluator.ProcessAttackEvent(
      AttackEvent(TestAttackPower, &TestDefenderHP, 1.f));
  CHECK(TestDefenderHP == 5); // NOLINT [readability/check]
}
