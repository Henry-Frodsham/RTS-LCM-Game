// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <algorithm>

#include "sim/Globe.h"
#include "core/SimMath.h"

// the part of the world behind a rectangle on screen: what a box drag
// selects (see CameraSnapshot::BoxVolume). a point is inside when it is on
// the positive side of every plane
struct ScreenBoxVolume {
  // top, right, bottom, left, then the camera's near plane. open at the far
  // end, so distance never drops a unit out of a box drawn around it
  SimPlane Planes[5];
};

// a rectangle on a viewport, in its relative space: 0 to 1 across and down
// from the top left
struct ScreenRect {
  float Left = 0.f;
  float Top = 0.f;
  float Width = 0.f;
  float Height = 0.f;
  bool Contains(float X, float Y) const {
    return X >= Left && X <= Left + Width && Y >= Top && Y <= Top + Height;
  }
};

// a viewport's camera as plain data, so the thread an instance runs on can
// turn its cursor into a ray itself. the camera is owned by the render
// thread, so building the ray used to mean sending the cursor
// there and waiting a frame or more for the answer - every frame, while the
// hold-to-preview gesture was held.
//
// RenderSystem takes one of these for every viewport a device controls at
// the end of each RenderFrame and sends it to that player's instance (see
// RenderSystem::PublishCameraSnapshots), so a ray built from it goes through
// the scene as the player last saw it
struct CameraSnapshot {
  bool operator==(const CameraSnapshot&) const = default;

  // the inverse of the camera's projection * view matrix, M[row][column] as
  // Ogre::Matrix4 lays it out. it takes a point in normalised device
  // coordinates back into the world
  float InverseViewProjection[4][4] = {};
  // the projection * view matrix itself, laid out the same way. it takes a
  // point in the world to the screen, which is how a unit's banner is placed
  // (UnitBanners.h)
  float ViewProjection[4][4] = {};
  // the viewport's width over its height, so something meant to be square on
  // screen can be in the 0-1 space, which is stretched to the viewport
  float Aspect = 1.f;

  // where the camera is, in world space. a box drag leaves out what is
  // beyond the globe's horizon from here
  Vec3 Position;

  // where a point in the world appears on the viewport, in the same 0-1 space
  // as RayThrough. false for one behind the camera, whose perspective divide
  // would mirror it back onto the screen. a point beside the viewport is
  // still placed, outside 0-1
  bool Project(const Vec3& World, float* OutX, float* OutY) const {
    const auto& M = ViewProjection;
    auto Row = [&](int R) {
      return M[R][0] * World.x + M[R][1] * World.y + M[R][2] * World.z +
             M[R][3];
    };
    // for a perspective projection w is the point's depth in front of the
    // camera
    const float W = Row(3);
    if (W <= 0.f) {
      return false;
    }
    *OutX = (Row(0) / W) * 0.5f + 0.5f;
    *OutY = 0.5f - (Row(1) / W) * 0.5f;
    return true;
  }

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
    auto Row = [&](int R) {
      return (M[R][0] * V.x + M[R][1] * V.y + M[R][2] * V.z + M[R][3]) * InvW;
    };
    return Vec3(Row(0), Row(1), Row(2));
  }
};

// where a ray in the render side's world space meets the globe, the hit
// point back in that world space.
//
// the drawn globe sits one Center further out than Globe's own frame: its
// vertices already include Center and GlobeInterface moves its scene node to
// Center as well (see step 2 commit 7 in docs/SoftRestartPlan.md). this
// undoes that offset, so a cursor ray agrees with what is on screen, without
// reading the scene node from a thread that doesn't own it. Center is always
// zero today
inline GlobeRayHit CastWorldRayAtGlobe(const Globe& G, const SimRay& WorldRay) {
  GlobeRayHit Hit =
      G.CastRay(SimRay(WorldRay.Origin - G.GetCenter(), WorldRay.Direction));
  if (Hit.DidHit) {
    Hit.HitPoint += G.GetCenter();
  }
  return Hit;
}
