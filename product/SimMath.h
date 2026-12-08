// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cmath>

// the simulation's own vector type. the simulation (WorldManager, ECSHelper,
// components, Pathfinder) uses this rather than Ogre::Vector3, so that it
// does not depend on the renderer and the renderer can be replaced.
// conversion to and from Ogre's types lives in OgreConversions.h, which only
// code at the boundary with the renderer includes
struct Vec3 {
  float x = 0.f;
  float y = 0.f;
  float z = 0.f;

  constexpr Vec3() = default;
  constexpr Vec3(float X, float Y, float Z) : x(X), y(Y), z(Z) {}

  constexpr Vec3 operator+(const Vec3& O) const {
    return {x + O.x, y + O.y, z + O.z};
  }
  constexpr Vec3 operator-(const Vec3& O) const {
    return {x - O.x, y - O.y, z - O.z};
  }
  constexpr Vec3 operator-() const { return {-x, -y, -z}; }
  constexpr Vec3 operator*(float S) const { return {x * S, y * S, z * S}; }
  constexpr Vec3 operator/(float S) const { return {x / S, y / S, z / S}; }

  Vec3& operator+=(const Vec3& O) {
    x += O.x;
    y += O.y;
    z += O.z;
    return *this;
  }
  Vec3& operator-=(const Vec3& O) {
    x -= O.x;
    y -= O.y;
    z -= O.z;
    return *this;
  }
  Vec3& operator*=(float S) {
    x *= S;
    y *= S;
    z *= S;
    return *this;
  }

  constexpr bool operator==(const Vec3& O) const {
    return x == O.x && y == O.y && z == O.z;
  }
  constexpr bool operator!=(const Vec3& O) const { return !(*this == O); }

  constexpr float Dot(const Vec3& O) const {
    return x * O.x + y * O.y + z * O.z;
  }
  constexpr Vec3 Cross(const Vec3& O) const {
    return {y * O.z - z * O.y, z * O.x - x * O.z, x * O.y - y * O.x};
  }
  constexpr float SquaredLength() const { return Dot(*this); }
  float Length() const { return std::sqrt(SquaredLength()); }

  // a zero-length vector is returned unchanged rather than divided by zero
  Vec3 Normalised() const {
    const float Len = Length();
    return Len > 0.f ? *this / Len : *this;
  }

  // some unit vector at right angles to this one. which one is arbitrary,
  // but stable: the same rule as Ogre::Vector3::perpendicular, so a unit
  // placed on the same surface normal starts facing the same way it did
  // before the simulation had its own math
  Vec3 Perpendicular() const {
    const Vec3 Perp = std::fabs(x) > std::fabs(z) ? Vec3(-y, x, 0.f)
                                                  : Vec3(0.f, -z, y);
    return Perp.Normalised();
  }

  static constexpr Vec3 Zero() { return {0.f, 0.f, 0.f}; }
  static constexpr Vec3 UnitX() { return {1.f, 0.f, 0.f}; }
  static constexpr Vec3 UnitY() { return {0.f, 1.f, 0.f}; }
  static constexpr Vec3 UnitZ() { return {0.f, 0.f, 1.f}; }
};

constexpr Vec3 operator*(float S, const Vec3& V) { return V * S; }
