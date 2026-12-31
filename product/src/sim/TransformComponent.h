// Copyright (c) 2026 Henry Frodsham
#pragma once
#include "engine/core/SimMath.h"

// where a unit is, owned by the simulation. the scene node is only a copy of
// this for drawing: movement reads and writes Position here and tells the
// render side the result, rather than reading the node back.
//
// Up is the surface normal the unit is standing on, which together with
// FacingComponent::Forward is the unit's whole orientation
struct TransformComponent {
  Vec3 Position;
  Vec3 Up;
  TransformComponent(Vec3 Pos, Vec3 SurfaceUp) : Position(Pos), Up(SurfaceUp) {}
};
