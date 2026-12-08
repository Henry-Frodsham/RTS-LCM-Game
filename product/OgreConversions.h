// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <OGRE/Ogre.h>

#include "SimMath.h"

// the one place the simulation's math types meet Ogre's. include this only
// where data crosses between the simulation and the renderer - never from a
// component or anything else the simulation is built from
inline Ogre::Vector3 ToOgre(const Vec3& V) {
  return Ogre::Vector3(V.x, V.y, V.z);
}

inline Vec3 ToSim(const Ogre::Vector3& V) { return Vec3(V.x, V.y, V.z); }

inline Ogre::Ray ToOgre(const SimRay& R) {
  return Ogre::Ray(ToOgre(R.Origin), ToOgre(R.Direction));
}

inline SimRay ToSim(const Ogre::Ray& R) {
  return SimRay(ToSim(R.getOrigin()), ToSim(R.getDirection()));
}
