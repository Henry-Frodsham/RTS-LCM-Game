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
  // multiplies by the inverse rather than dividing each component, as Ogre
  // does, so results carried over from Ogre's math come out bit for bit
  constexpr Vec3 operator/(float S) const { return *this * (1.f / S); }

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
    return Len > 0.f ? *this * (1.f / Len) : *this;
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

constexpr float kPi = 3.14159265358979323846f;

// a half line from Origin along Direction. Direction need not be unit length,
// but distances along the ray are then in multiples of its length
// a 2D vector: how far a cursor or stick moved across the screen
struct Vec2 {
  float x = 0.f;
  float y = 0.f;

  constexpr Vec2() = default;
  constexpr Vec2(float X, float Y) : x(X), y(Y) {}

  constexpr bool operator==(const Vec2& O) const { return x == O.x && y == O.y; }
  constexpr bool operator!=(const Vec2& O) const { return !(*this == O); }
};

struct SimRay {
  Vec3 Origin;
  Vec3 Direction;

  constexpr SimRay() = default;
  constexpr SimRay(const Vec3& O, const Vec3& D) : Origin(O), Direction(D) {}

  constexpr Vec3 PointAt(float T) const { return Origin + Direction * T; }
};

struct RaySphereResult {
  bool Hit = false;
  float Distance = 0.f;
};

// where a ray first meets a sphere. the same test as Ogre's Ray::intersects,
// kept identical so ray casts against the globe pick the same tiles they did:
//  - an origin inside the sphere hits at distance 0
//  - otherwise the nearer crossing is reported, or the farther one if the
//    nearer is behind the origin. a sphere wholly behind the origin still
//    reports a hit, at a negative distance, so a caller that only wants hits
//    ahead has to check the sign
inline RaySphereResult IntersectRaySphere(const SimRay& Ray,
                                          const Vec3& Centre, float Radius) {
  const Vec3 ToOrigin = Ray.Origin - Centre;
  if (ToOrigin.SquaredLength() <= Radius * Radius) {
    return {true, 0.f};
  }

  const float A = Ray.Direction.Dot(Ray.Direction);
  const float B = 2 * ToOrigin.Dot(Ray.Direction);
  const float C = ToOrigin.Dot(ToOrigin) - Radius * Radius;
  const float Discriminant = (B * B) - (4 * A * C);
  if (Discriminant < 0) {
    return {false, 0.f};
  }

  float T = (-B - std::sqrt(Discriminant)) / (2 * A);
  if (T < 0) {
    T = (-B + std::sqrt(Discriminant)) / (2 * A);
  }
  return {true, T};
}

// a plane, as the points P where Normal.Dot(P) + D == 0. the side Normal
// points into is the positive one: SignedDistance is positive there, and is
// a distance when Normal is unit length. the same convention as Ogre::Plane
struct SimPlane {
  Vec3 Normal;
  float D = 0.f;

  constexpr SimPlane() = default;
  constexpr SimPlane(const Vec3& N, float InD) : Normal(N), D(InD) {}

  // the plane through Point facing Normal
  static constexpr SimPlane Through(const Vec3& Point, const Vec3& N) {
    return SimPlane(N, -N.Dot(Point));
  }

  constexpr float SignedDistance(const Vec3& Point) const {
    return Normal.Dot(Point) + D;
  }
};

// whether a viewer at Viewer can't see Point over the curve of a sphere,
// Centre and Radius: true once Point is past the horizon, where the line of
// sight is tangent to the sphere. a viewer inside the sphere has no horizon,
// and sees everything
inline bool IsBeyondHorizon(const Vec3& Viewer, const Vec3& Point,
                            const Vec3& Centre, float Radius) {
  if (Radius <= 0.f) {
    return false;
  }
  const Vec3 ToViewer = Viewer - Centre;
  const Vec3 ToPoint = Point - Centre;
  if (ToViewer.SquaredLength() <= Radius * Radius) {
    return false;
  }
  return ToViewer.Dot(ToPoint) < Radius * Radius;
}
