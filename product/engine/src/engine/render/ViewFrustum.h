// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>

#include "engine/render/OrbitCamera.h"
#include "engine/core/SimMath.h"

// the six planes bounding what a camera sees, facing inwards. no renderer
// types: built from OrbitCamera's view projection, whose depth runs -1 to 1
struct ViewFrustum {
  // left, right, bottom, top, near, far
  std::array<SimPlane, 6> Planes;

  // the Gribb-Hartmann planes: each is the last row of the matrix plus or
  // minus one of the others, normalised so SignedDistance is a distance
  static ViewFrustum FromViewProjection(const Mat4& ViewProjection) {
    const auto& M = ViewProjection.M;
    auto Row = [&M](int R) {
      return std::array<float, 4>{M[R][0], M[R][1], M[R][2], M[R][3]};
    };
    const auto W = Row(3);
    ViewFrustum Frustum;
    for (int Axis = 0; Axis < 3; ++Axis) {
      const auto A = Row(Axis);
      for (int Side = 0; Side < 2; ++Side) {
        const float Sign = Side == 0 ? 1.f : -1.f;
        const Vec3 Normal(W[0] + Sign * A[0], W[1] + Sign * A[1],
                          W[2] + Sign * A[2]);
        const float Length = Normal.Length();
        const float D = W[3] + Sign * A[3];
        Frustum.Planes[Axis * 2 + Side] =
            Length > 0.f ? SimPlane(Normal / Length, D / Length)
                         : SimPlane(Normal, D);
      }
    }
    return Frustum;
  }

  // false only when the sphere is wholly outside one of the planes. a sphere
  // near a corner can pass while outside, which only costs a draw
  bool Intersects(const Vec3& Centre, float Radius) const {
    for (const SimPlane& Plane : Planes) {
      if (Plane.SignedDistance(Centre) < -Radius) {
        return false;
      }
    }
    return true;
  }
};
