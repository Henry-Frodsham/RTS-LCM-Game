// Copyright (c) 2026 Henry Frodsham
#pragma once
#include "engine/core/SimMath.h"
#include "sim/Globe.h"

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
