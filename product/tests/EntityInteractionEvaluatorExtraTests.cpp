// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include "sim/EntityInteractionEvaluator.h"
#include "sim/MatrixableInteractionEvent.h"

TEST_CASE("EntityInteractionEvaluator - zero attack power leaves HP "
         "unchanged") {
  EntityInteractionEvaluator Evaluator;
  float HP = 10.f;
  Evaluator.ProcessAttackEvent(AttackEvent(0.f, &HP, 1.f));
  CHECK(HP == 10.f);
}

TEST_CASE("EntityInteractionEvaluator - zero delta time leaves HP "
         "unchanged") {
  EntityInteractionEvaluator Evaluator;
  float HP = 10.f;
  Evaluator.ProcessAttackEvent(AttackEvent(5.f, &HP, 0.f));
  CHECK(HP == 10.f);
}

TEST_CASE("EntityInteractionEvaluator - HP can go negative when attack "
         "power exceeds remaining HP") {
  EntityInteractionEvaluator Evaluator;
  float HP = 3.f;
  Evaluator.ProcessAttackEvent(AttackEvent(10.f, &HP, 1.f));
  CHECK(HP == -7.f);
}

TEST_CASE("EntityInteractionEvaluator - multiple attacks apply "
         "cumulatively") {
  EntityInteractionEvaluator Evaluator;
  float HP = 20.f;
  Evaluator.ProcessAttackEvent(AttackEvent(4.f, &HP, 1.f));
  Evaluator.ProcessAttackEvent(AttackEvent(6.f, &HP, 1.f));
  CHECK(HP == 10.f);
}
