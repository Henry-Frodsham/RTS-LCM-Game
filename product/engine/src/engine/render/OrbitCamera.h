// Copyright (c) 2026 Henry Frodsham
#pragma once
#include "engine/core/SimMath.h"

struct Quat;

// a 4x4 matrix, M[row][column], acting on column vectors (M * v), the way
// Ogre::Matrix4 lays it out
struct Mat4 {
  float M[4][4] = {};

  static Mat4 Identity();
  Mat4 operator*(const Mat4& O) const;
  // the general inverse. a singular matrix gives all zeros
  Mat4 Inverse() const;
  // a point through the matrix with w = 1, divided by the w that comes out:
  // what Ogre's Matrix4 * Vector3 does
  Vec3 TransformPoint(const Vec3& P) const;
  // scaled, then rotated, then moved: the order a scene node put its own
  // scale, orientation and position together in
  static Mat4 FromTransform(const Vec3& Position, const Quat& Rotation,
                            float Scale);
};

// a rotation, as Ogre::Quaternion holds one: w, then the axis part
struct Quat {
  float w = 1.f, x = 0.f, y = 0.f, z = 0.f;

  static Quat FromAngleAxis(float Radians, const Vec3& Axis);
  // the rotation whose columns are the three axes, which must be a right
  // handed orthonormal basis. as Ogre's Quaternion::FromAxes
  static Quat FromAxes(const Vec3& X, const Vec3& Y, const Vec3& Z);
  // the shortest rotation taking From's direction onto To's, as Ogre's
  // Vector3::getRotationTo with no fallback axis
  static Quat RotationBetween(const Vec3& From, const Vec3& To);
  Quat operator*(const Quat& O) const;
  Vec3 Rotate(const Vec3& V) const;
  Quat Normalised() const;
  // rows are the rotated x, y and z axes' components, M[row][column]
  void ToRotationMatrix(float Out[3][3]) const;
};

// a camera that orbits a point at a distance, turned by yaw (about world y)
// then pitch (about its own x), looking down its own -z at the point. the
// view and projection are built the way Ogre's camera builds them, so
// whatever draws with these matrices sees what an Ogre camera with the same
// position, orientation, field of view and clip planes saw
//
// no renderer types: RenderSystem hands the matrices to bgfx
class OrbitCamera {
 public:
  // Ogre's default, which the game never changed
  static constexpr float kFieldOfViewY = kPi / 4.f;
  // how far up or down the camera can turn, about 88 degrees
  static constexpr float kPitchLimit = 1.53589f;

  void SetClipDistances(float Near, float Far);
  void SetDistanceLimits(float Min, float Max);

  // faces the point straight on from +z, at Distance (clamped to the limits)
  void Init(const Vec3& OrbitPoint, float Distance);
  // turns by the motion (x yaws, y pitches, both in radians, subtracted) and
  // places the camera round OrbitPoint
  void Orbit(float DeltaX, float DeltaY, const Vec3& OrbitPoint);
  // moves the distance by Delta, clamped to the limits, without moving the
  // camera (Dolly does both)
  void Zoom(float Delta);
  // a scroll of WheelDelta notches: a tenth of the zoom range each, in for a
  // positive one. moves the camera
  void Dolly(float WheelDelta, const Vec3& OrbitPoint);

  Vec3 Position() const { return CameraPosition; }
  Quat Orientation() const { return CameraOrientation; }
  float Distance() const { return OrbitDistance; }
  float Yaw() const { return YawRadians; }
  float Pitch() const { return PitchRadians; }
  float NearClip() const { return NearDistance; }
  float FarClip() const { return FarDistance; }

  // world space into the camera's: the inverse of its position and
  // orientation
  Mat4 View() const;
  // the camera's space into clip space, depth from -1 at the near plane to 1
  // at the far one. Aspect is the viewport's width over its height
  Mat4 Projection(float Aspect) const;
  Mat4 ViewProjection(float Aspect) const {
    return Projection(Aspect) * View();
  }

 private:
  void Place(const Vec3& OrbitPoint);

  float YawRadians = 0.f;
  float PitchRadians = 0.f;
  float OrbitDistance = 0.f;
  float MinDistance = 0.f;
  float MaxDistance = 0.f;
  // Ogre's defaults until the globe sets them
  float NearDistance = 100.f;
  float FarDistance = 100000.f;

  Vec3 CameraPosition;
  Quat CameraOrientation;
};
