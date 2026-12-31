// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cmath>
#include <entt/entt.hpp>
#include <algorithm>  // NOLINT(build/include_order)
#include <limits>     // NOLINT(build/include_order)
#include <vector>     // NOLINT(build/include_order)

#include "engine/core/CameraSnapshot.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/Globe.h"
#include "engine/core/SimMath.h"
#include "sim/TransformComponent.h"

// how far along Ray it first meets an upright cylinder: one standing on Base,
// its axis along Up (unit length), Radius wide and Height tall, closed at
// both ends. the side and both end caps are tested, so a ray from straight
// above hits the top. a ray starting inside the cylinder meets it where it
// leaves. false if the ray never meets it ahead of its origin.
//
// Ray.Direction must be unit length for OutDistance to be a distance
inline bool IntersectRayUprightCylinder(const SimRay& Ray, const Vec3& Base,
                                        const Vec3& Up, float Radius,
                                        float Height, float* OutDistance) {
  const Vec3 FromBase = Ray.Origin - Base;
  const float AlongStart = FromBase.Dot(Up);  // height of the origin
  const float AlongStep = Ray.Direction.Dot(Up);
  // both measured across the axis, so the side is a circle in this plane
  const Vec3 AcrossStart = FromBase - Up * AlongStart;
  const Vec3 AcrossStep = Ray.Direction - Up * AlongStep;
  const float RadiusSquared = Radius * Radius;

  float Best = std::numeric_limits<float>::max();
  bool Hit = false;
  const auto Consider = [&](float T) {
    if (T >= 0.f && T < Best) {
      Best = T;
      Hit = true;
    }
  };

  // the side: |AcrossStart + T * AcrossStep| = Radius, between the caps.
  // a ray running along the axis never crosses it, and is left to the caps
  const float A = AcrossStep.SquaredLength();
  if (A > 1e-12f) {
    const float B = 2.f * AcrossStart.Dot(AcrossStep);
    const float C = AcrossStart.SquaredLength() - RadiusSquared;
    const float Discriminant = B * B - 4.f * A * C;
    if (Discriminant >= 0.f) {
      const float Root = std::sqrt(Discriminant);
      for (const float T : {(-B - Root) / (2.f * A), (-B + Root) / (2.f * A)}) {
        const float Along = AlongStart + T * AlongStep;
        if (Along >= 0.f && Along <= Height) {
          Consider(T);
        }
      }
    }
  }

  // the caps: where the ray crosses the base and top planes, if that point
  // is within Radius of the axis
  if (std::fabs(AlongStep) > 1e-12f) {
    for (const float CapHeight : {0.f, Height}) {
      const float T = (CapHeight - AlongStart) / AlongStep;
      if ((AcrossStart + AcrossStep * T).SquaredLength() <= RadiusSquared) {
        Consider(T);
      }
    }
  }

  if (Hit) {
    *OutDistance = Best;
  }
  return Hit;
}

struct SelectablePick {
  entt::entity Entity = entt::null;
  float Distance = 0.f;

  bool HasEntity() const { return Entity != entt::null; }
};

// the selectable entity (SelectableComponent) Ray meets first, closer than
// MaxDistance: the click's unit pick. MaxDistance is how far the ray goes
// before it meets the ground, so a unit on the far side of the globe can't
// be picked through it. entities tied on distance go to the lower entity
// value, so the answer doesn't depend on the registry's storage order.
//
// every selectable is tested. the spatial index (SpatialIndex.h) only holds
// units that can fight, and filling one with cities as well every tick would
// cost more than walking them once for a click, which happens a few times a
// second at most. a ray at a low angle can also meet a unit a long way from
// where it meets the ground, so "units near the hit" could miss the one in
// front
inline SelectablePick PickSelectable(const entt::registry& Registry,
                                     const SimRay& Ray, float MaxDistance) {
  SelectablePick Pick;
  Pick.Distance = MaxDistance;

  auto Selectables = Registry.view<SelectableComponent, TransformComponent>();
  for (auto [Entity, Shape, Transform] : Selectables.each()) {
    float Distance = 0.f;
    const bool HitSelf = IntersectRayUprightCylinder(
        Ray, Transform.Position, Transform.Up, Shape.Radius, Shape.Height,
        &Distance);
    float OnZone = 0.f;
    const bool HitZone =
        Shape.ZoneRadius > 0.f &&
        IntersectRayUprightCylinder(Ray, Shape.ZoneMiddle, Transform.Up,
                                    Shape.ZoneRadius, Shape.Height, &OnZone);
    if (!HitSelf && !HitZone) {
      continue;
    }
    if (HitZone && (!HitSelf || OnZone < Distance)) {
      Distance = OnZone;
    }
    const bool Closer = Distance < Pick.Distance;
    const bool TiedAndLower = Distance == Pick.Distance && Pick.HasEntity() &&
                              Entity < Pick.Entity;
    if (Closer || TiedAndLower) {
      Pick.Entity = Entity;
      Pick.Distance = Distance;
    }
  }
  return Pick;
}

// whether any part of an upright cylinder (the same shape as
// IntersectRayUprightCylinder's) is inside Volume. it is left out only when
// the whole of it is behind one of the planes: for each, the point of the
// cylinder furthest in front is found and checked. a unit the edge of a box
// passes through is in it, as it was when the render side tested the mesh's
// bounding box. the planes' normals must be unit length
inline bool UprightCylinderTouchesVolume(const ScreenBoxVolume& Volume,
                                         const Vec3& Base, const Vec3& Up,
                                         float Radius, float Height) {
  for (const SimPlane& Plane : Volume.Planes) {
    const float Along = Plane.Normal.Dot(Up);
    // the furthest point is on the rim of whichever cap is further in front,
    // on the side of the rim the normal leans towards
    const float Across = (Plane.Normal - Up * Along).Length();
    const float Furthest = Plane.SignedDistance(Base) +
                           std::max(0.f, Along * Height) + Radius * Across;
    if (Furthest < 0.f) {
      return false;
    }
  }
  return true;
}

// every selectable entity (SelectableComponent) a box drag encloses, in
// entity order: those whose pick shape touches Volume and that stand on the
// side of WorldGlobe a viewer at Viewer can see. the volume carries on
// straight through the planet, so without the horizon a box dragged over the
// edge of the globe would pick up whatever stands on the far side.
// WorldGlobe may be null, with no globe to hide anything
inline std::vector<entt::entity> SelectablesInBox(
    const entt::registry& Registry, const ScreenBoxVolume& Volume,
    const Vec3& Viewer, const Globe* WorldGlobe) {
  std::vector<entt::entity> Enclosed;
  auto Selectables = Registry.view<SelectableComponent, TransformComponent>();
  for (auto [Entity, Shape, Transform] : Selectables.each()) {
    if (WorldGlobe &&
        IsBeyondHorizon(Viewer, Transform.Position, WorldGlobe->GetCenter(),
                        WorldGlobe->GetRadius())) {
      continue;
    }
    if (UprightCylinderTouchesVolume(Volume, Transform.Position, Transform.Up,
                                     Shape.Radius, Shape.Height) ||
        (Shape.ZoneRadius > 0.f &&
         UprightCylinderTouchesVolume(Volume, Shape.ZoneMiddle, Transform.Up,
                                      Shape.ZoneRadius, Shape.Height))) {
      Enclosed.push_back(Entity);
    }
  }
  // the registry's storage order changes as entities come and go
  std::sort(Enclosed.begin(), Enclosed.end());
  return Enclosed;
}
