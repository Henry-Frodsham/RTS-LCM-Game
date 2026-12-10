// Copyright (c) 2025 Henry Frodsham
#include <memory>

#include "sim/EntityInteractionEvaluator.h"

EntityInteractionEvaluator::EntityInteractionEvaluator() {
  // predefine attack matrix to reduce overhead
  Eigen::MatrixXf CombatMatrix(2, 2);
  CombatMatrix << 0.0f, 0.0f, -1.0f, 0.0f;

  AttackMatrix = std::make_unique<TransformationMatrix>(CombatMatrix);
}

// evaluate an attack event using the predefined matrix
void EntityInteractionEvaluator::ProcessAttackEvent(AttackEvent Event) {
  *Event.DefendingEntityHP -= Event.AttackPower * Event.DeltaTime;
}
