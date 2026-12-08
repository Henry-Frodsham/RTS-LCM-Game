// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <algorithm>

#include "Globe.h"
#include "SimMath.h"

// the part of the world behind a rectangle on screen: what a box drag
// selects (see CameraSnapshot::BoxVolume). a point is inside when it is on
// the positive side of every plane
struct ScreenBoxVolume {
  // top, right, bottom, left, then the camera's near plane. open at the far
  // end, so distance never drops a unit out of a box drawn around it
  SimPlane Planes[5];
};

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

  // where the camera is, in world space. a box drag leaves out what is
  // beyond the globe's horizon from here
  Vec3 Position;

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

  // the volume behind a rectangle on the viewport, in the same 0-1 space as
  // RayThrough, corners in any order. built the way Ogre's
  // Camera::getCameraToViewportBoxVolume builds it: each side is the plane
  // through the camera holding the rays through two neighbouring corners,
  // and the near plane closes it off at the front
  //
  // a box narrower or shorter than kMinBoxExtent is widened about its centre
  // to that size. two corners on the same row or column give two identical
  // rays, whose cross product is zero: the side plane between them would have
  // no normal, never leave anything out, and a box dragged straight across
  // the screen would take every unit on that row from edge to edge
  ScreenBoxVolume BoxVolume(float X0, float Y0, float X1, float Y1) const {
    float Left = std::min(X0, X1);
    float Right = std::max(X0, X1);
    float Top = std::min(Y0, Y1);
    float Bottom = std::max(Y0, Y1);
    WidenToMinimum(&Left, &Right);
    WidenToMinimum(&Top, &Bottom);
    const Vec3 TopLeft = RayThrough(Left, Top).Direction;
    const Vec3 TopRight = RayThrough(Right, Top).Direction;
    const Vec3 BottomLeft = RayThrough(Left, Bottom).Direction;
    const Vec3 BottomRight = RayThrough(Right, Bottom).Direction;
    const SimRay Centre = RayThrough(0.5f, 0.5f);

    // each cross product points into the box
    const auto Side = [this](const Vec3& A, const Vec3& B) {
      return SimPlane::Through(Position, A.Cross(B).Normalised());
    };
    ScreenBoxVolume Volume;
    Volume.Planes[0] = Side(TopLeft, TopRight);
    Volume.Planes[1] = Side(TopRight, BottomRight);
    Volume.Planes[2] = Side(BottomRight, BottomLeft);
    Volume.Planes[3] = Side(BottomLeft, TopLeft);
    // the centre ray starts on the near plane and runs straight out of it
    Volume.Planes[4] = SimPlane::Through(Centre.Origin, Centre.Direction);
    return Volume;
  }

  // the narrowest a box's side can be, in the same 0-1 space as its corners:
  // about a pixel on a 1000 pixel viewport
  static constexpr float kMinBoxExtent = 1e-3f;

 private:
  static void WidenToMinimum(float* Low, float* High) {
    if (*High - *Low < kMinBoxExtent) {
      const float Middle = (*Low + *High) * 0.5f;
      *Low = Middle - kMinBoxExtent * 0.5f;
      *High = Middle + kMinBoxExtent * 0.5f;
    }
  }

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
