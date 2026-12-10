// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <memory>

#include "sim/MatrixableInteractionEvent.h"
#include "core/TransformationMatrix.h"

// acts as a processor for entity interactions, and checks if they can be
// evaluated using a matrix. called directly on the world thread: it never had
// anything to receive from another one
class EntityInteractionEvaluator {
 public:
  EntityInteractionEvaluator();

  void ProcessAttackEvent(AttackEvent Event);

 private:
  std::unique_ptr<TransformationMatrix> AttackMatrix;
};
