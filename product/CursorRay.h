// Copyright (c) 2026 Henry Frodsham
#pragma once
#include "Globe.h"
#include "SimMath.h"

// a viewport's camera as plain data, so the thread an instance runs on can
// turn its cursor into a ray itself. the camera is an Ogre object owned by
// the render thread, so building the ray used to mean sending the cursor
// there and waiting a frame or more for the answer - every frame, while the
// hold-to-preview gesture was held.
//
// RenderSystem takes one of these for every viewport a device controls at
// the end of each RenderFrame (see RenderSystem::TryGetCameraSnapshot), so a
// ray built from it goes through the scene as the player last saw it
struct CameraSnapshot {
  // the inverse of the camera's projection * view matrix, M[row][column] as
  // Ogre::Matrix4 lays it out. it takes a point in normalised device
  // coordinates back into the world
  float InverseViewProjection[4][4] = {};

  // the ray from the camera through a point on the viewport, in the same
  // normalised 0-1 space (origin top left) as ActionContext::MouseX/Y.
  // the same arithmetic as Ogre::Camera::getCameraToViewportRay, so the
  // cursor picks exactly what it did when the render thread built the ray
  SimRay RayThrough(float ScreenX, float ScreenY) const {
    const float Nx = (2.0f * ScreenX) - 1.0f;
    const float Ny = 1.0f - (2.0f * ScreenY);
    // from the near plane to halfway into the depth range rather than to the
    // far plane, which an infinite projection puts at infinity
    const Vec3 Origin = Unproject(Vec3(Nx, Ny, -1.f));
    const Vec3 Target = Unproject(Vec3(Nx, Ny, 0.f));
    return SimRay(Origin, (Target - Origin).Normalised());
  }

 private:
  // a point through the matrix, then divided by w, as Ogre's
  // Matrix4 * Vector3 does it
  Vec3 Unproject(const Vec3& V) const {
    const auto& M = InverseViewProjection;
    const float InvW =
        1.0f / (M[3][0] * V.x + M[3][1] * V.y + M[3][2] * V.z + M[3][3]);
    return Vec3((M[0][0] * V.x + M[0][1] * V.y + M[0][2] * V.z + M[0][3]) * InvW,
                (M[1][0] * V.x + M[1][1] * V.y + M[1][2] * V.z + M[1][3]) * InvW,
                (M[2][0] * V.x + M[2][1] * V.y + M[2][2] * V.z + M[2][3]) * InvW);
  }
};

// where a ray in the render side's world space meets the globe, the hit
// point back in that world space.
//
// the drawn globe sits one Center further out than Globe's own frame: its
// vertices already include Center and GlobeInterface moves its scene node to
// Center as well (see step 2 commit 7 in documents/SoftRestartPlan.md). this
// undoes that offset the way GlobeInterface::CastRayFromWorld does, so a
// cursor ray agrees with what is on screen, without reading the scene node
// from a thread that doesn't own it. Center is always zero today
inline GlobeRayHit CastWorldRayAtGlobe(const Globe& G, const SimRay& WorldRay) {
  GlobeRayHit Hit =
      G.CastRay(SimRay(WorldRay.Origin - G.GetCenter(), WorldRay.Direction));
  if (Hit.DidHit) {
    Hit.HitPoint += G.GetCenter();
  }
  return Hit;
}
