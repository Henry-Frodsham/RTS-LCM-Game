// Copyright (c) 2026 Henry Frodsham
#include "render/OrbitCamera.h"

#include <algorithm>
#include <cmath>

Mat4 Mat4::Identity() {
  Mat4 I;
  for (int i = 0; i < 4; ++i) {
    I.M[i][i] = 1.f;
  }
  return I;
}

Mat4 Mat4::operator*(const Mat4& O) const {
  Mat4 R;
  for (int Row = 0; Row < 4; ++Row) {
    for (int Col = 0; Col < 4; ++Col) {
      R.M[Row][Col] = M[Row][0] * O.M[0][Col] + M[Row][1] * O.M[1][Col] +
                      M[Row][2] * O.M[2][Col] + M[Row][3] * O.M[3][Col];
    }
  }
  return R;
}

// by cofactors, laid out as Ogre::Matrix4::inverse does it
Mat4 Mat4::Inverse() const {
  const float m00 = M[0][0], m01 = M[0][1], m02 = M[0][2], m03 = M[0][3];
  const float m10 = M[1][0], m11 = M[1][1], m12 = M[1][2], m13 = M[1][3];
  const float m20 = M[2][0], m21 = M[2][1], m22 = M[2][2], m23 = M[2][3];
  const float m30 = M[3][0], m31 = M[3][1], m32 = M[3][2], m33 = M[3][3];

  float v0 = m20 * m31 - m21 * m30;
  float v1 = m20 * m32 - m22 * m30;
  float v2 = m20 * m33 - m23 * m30;
  float v3 = m21 * m32 - m22 * m31;
  float v4 = m21 * m33 - m23 * m31;
  float v5 = m22 * m33 - m23 * m32;

  const float t00 = +(v5 * m11 - v4 * m12 + v3 * m13);
  const float t10 = -(v5 * m10 - v2 * m12 + v1 * m13);
  const float t20 = +(v4 * m10 - v2 * m11 + v0 * m13);
  const float t30 = -(v3 * m10 - v1 * m11 + v0 * m12);

  const float Det = t00 * m00 + t10 * m01 + t20 * m02 + t30 * m03;
  if (Det == 0.f) {
    return Mat4();
  }
  const float InvDet = 1.f / Det;

  Mat4 R;
  R.M[0][0] = t00 * InvDet;
  R.M[1][0] = t10 * InvDet;
  R.M[2][0] = t20 * InvDet;
  R.M[3][0] = t30 * InvDet;

  R.M[0][1] = -(v5 * m01 - v4 * m02 + v3 * m03) * InvDet;
  R.M[1][1] = +(v5 * m00 - v2 * m02 + v1 * m03) * InvDet;
  R.M[2][1] = -(v4 * m00 - v2 * m01 + v0 * m03) * InvDet;
  R.M[3][1] = +(v3 * m00 - v1 * m01 + v0 * m02) * InvDet;

  v0 = m10 * m31 - m11 * m30;
  v1 = m10 * m32 - m12 * m30;
  v2 = m10 * m33 - m13 * m30;
  v3 = m11 * m32 - m12 * m31;
  v4 = m11 * m33 - m13 * m31;
  v5 = m12 * m33 - m13 * m32;

  R.M[0][2] = +(v5 * m01 - v4 * m02 + v3 * m03) * InvDet;
  R.M[1][2] = -(v5 * m00 - v2 * m02 + v1 * m03) * InvDet;
  R.M[2][2] = +(v4 * m00 - v2 * m01 + v0 * m03) * InvDet;
  R.M[3][2] = -(v3 * m00 - v1 * m01 + v0 * m02) * InvDet;

  v0 = m21 * m10 - m20 * m11;
  v1 = m22 * m10 - m20 * m12;
  v2 = m23 * m10 - m20 * m13;
  v3 = m22 * m11 - m21 * m12;
  v4 = m23 * m11 - m21 * m13;
  v5 = m23 * m12 - m22 * m13;

  R.M[0][3] = -(v5 * m01 - v4 * m02 + v3 * m03) * InvDet;
  R.M[1][3] = +(v5 * m00 - v2 * m02 + v1 * m03) * InvDet;
  R.M[2][3] = -(v4 * m00 - v2 * m01 + v0 * m03) * InvDet;
  R.M[3][3] = +(v3 * m00 - v1 * m01 + v0 * m02) * InvDet;
  return R;
}

Vec3 Mat4::TransformPoint(const Vec3& P) const {
  const float InvW =
      1.f / (M[3][0] * P.x + M[3][1] * P.y + M[3][2] * P.z + M[3][3]);
  return Vec3((M[0][0] * P.x + M[0][1] * P.y + M[0][2] * P.z + M[0][3]) * InvW,
              (M[1][0] * P.x + M[1][1] * P.y + M[1][2] * P.z + M[1][3]) * InvW,
              (M[2][0] * P.x + M[2][1] * P.y + M[2][2] * P.z + M[2][3]) * InvW);
}

Quat Quat::FromAngleAxis(float Radians, const Vec3& Axis) {
  const float Half = 0.5f * Radians;
  const float Sin = std::sin(Half);
  return Quat{std::cos(Half), Sin * Axis.x, Sin * Axis.y, Sin * Axis.z};
}

Quat Quat::FromAxes(const Vec3& X, const Vec3& Y, const Vec3& Z) {
  const float R[3][3] = {{X.x, Y.x, Z.x}, {X.y, Y.y, Z.y}, {X.z, Y.z, Z.z}};
  // Ken Shoemake's method, as Ogre's Quaternion::FromRotationMatrix has it
  Quat Q;
  const float Trace = R[0][0] + R[1][1] + R[2][2];
  if (Trace > 0.f) {
    float Root = std::sqrt(Trace + 1.f);
    Q.w = 0.5f * Root;
    Root = 0.5f / Root;
    Q.x = (R[2][1] - R[1][2]) * Root;
    Q.y = (R[0][2] - R[2][0]) * Root;
    Q.z = (R[1][0] - R[0][1]) * Root;
    return Q;
  }
  static constexpr int kNext[3] = {1, 2, 0};
  int I = 0;
  if (R[1][1] > R[0][0]) I = 1;
  if (R[2][2] > R[I][I]) I = 2;
  const int J = kNext[I];
  const int K = kNext[J];
  float Root = std::sqrt(R[I][I] - R[J][J] - R[K][K] + 1.f);
  float* Axis[3] = {&Q.x, &Q.y, &Q.z};
  *Axis[I] = 0.5f * Root;
  Root = 0.5f / Root;
  Q.w = (R[K][J] - R[J][K]) * Root;
  *Axis[J] = (R[J][I] + R[I][J]) * Root;
  *Axis[K] = (R[K][I] + R[I][K]) * Root;
  return Q;
}

Quat Quat::RotationBetween(const Vec3& From, const Vec3& To) {
  const Vec3 V0 = From.Normalised();
  const Vec3 V1 = To.Normalised();
  const float D = V0.Dot(V1);
  if (D >= 1.f) {
    return Quat();
  }
  if (D < (1e-6f - 1.f)) {
    // opposite: half a turn about any axis square to From
    Vec3 Axis = Vec3::UnitX().Cross(From);
    if (Axis.SquaredLength() < 1e-12f) {
      Axis = Vec3::UnitY().Cross(From);
    }
    return FromAngleAxis(kPi, Axis.Normalised());
  }
  const float S = std::sqrt((1.f + D) * 2.f);
  const float InvS = 1.f / S;
  const Vec3 C = V0.Cross(V1);
  return Quat{S * 0.5f, C.x * InvS, C.y * InvS, C.z * InvS}.Normalised();
}

Mat4 Mat4::FromTransform(const Vec3& Position, const Quat& Rotation,
                         float Scale) {
  float R[3][3];
  Rotation.ToRotationMatrix(R);
  Mat4 T = Mat4::Identity();
  for (int Row = 0; Row < 3; ++Row) {
    for (int Col = 0; Col < 3; ++Col) {
      T.M[Row][Col] = R[Row][Col] * Scale;
    }
  }
  T.M[0][3] = Position.x;
  T.M[1][3] = Position.y;
  T.M[2][3] = Position.z;
  return T;
}

Quat Quat::operator*(const Quat& O) const {
  return Quat{w * O.w - x * O.x - y * O.y - z * O.z,
              w * O.x + x * O.w + y * O.z - z * O.y,
              w * O.y + y * O.w + z * O.x - x * O.z,
              w * O.z + z * O.w + x * O.y - y * O.x};
}

Vec3 Quat::Rotate(const Vec3& V) const {
  const Vec3 Axis(x, y, z);
  Vec3 Uv = Axis.Cross(V);
  Vec3 Uuv = Axis.Cross(Uv);
  Uv *= (2.f * w);
  Uuv *= 2.f;
  return V + Uv + Uuv;
}

Quat Quat::Normalised() const {
  const float Length = std::sqrt(w * w + x * x + y * y + z * z);
  if (Length == 0.f) {
    return *this;
  }
  const float Inv = 1.f / Length;
  return Quat{w * Inv, x * Inv, y * Inv, z * Inv};
}

void Quat::ToRotationMatrix(float Out[3][3]) const {
  const float Tx = x + x, Ty = y + y, Tz = z + z;
  const float Twx = Tx * w, Twy = Ty * w, Twz = Tz * w;
  const float Txx = Tx * x, Txy = Ty * x, Txz = Tz * x;
  const float Tyy = Ty * y, Tyz = Tz * y, Tzz = Tz * z;
  Out[0][0] = 1.f - (Tyy + Tzz);
  Out[0][1] = Txy - Twz;
  Out[0][2] = Txz + Twy;
  Out[1][0] = Txy + Twz;
  Out[1][1] = 1.f - (Txx + Tzz);
  Out[1][2] = Tyz - Twx;
  Out[2][0] = Txz - Twy;
  Out[2][1] = Tyz + Twx;
  Out[2][2] = 1.f - (Txx + Tyy);
}

void OrbitCamera::SetClipDistances(float Near, float Far) {
  NearDistance = Near;
  FarDistance = Far;
}

void OrbitCamera::SetDistanceLimits(float Min, float Max) {
  MinDistance = Min;
  MaxDistance = Max;
}

void OrbitCamera::Init(const Vec3& OrbitPoint, float Distance) {
  YawRadians = 0.f;
  PitchRadians = 0.f;
  OrbitDistance = std::clamp(Distance, MinDistance, MaxDistance);
  CameraOrientation = Quat();
  CameraPosition = OrbitPoint + Vec3(0.f, 0.f, OrbitDistance);
}

void OrbitCamera::Orbit(float DeltaX, float DeltaY, const Vec3& OrbitPoint) {
  YawRadians -= DeltaX;
  PitchRadians -= DeltaY;
  PitchRadians = std::clamp(PitchRadians, -kPitchLimit, kPitchLimit);
  // normalised, as an Ogre scene node normalises the orientation it's given
  CameraOrientation = (Quat::FromAngleAxis(YawRadians, Vec3::UnitY()) *
                       Quat::FromAngleAxis(PitchRadians, Vec3::UnitX()))
                          .Normalised();
  Place(OrbitPoint);
}

void OrbitCamera::Zoom(float Delta) {
  OrbitDistance = std::clamp(OrbitDistance + Delta, MinDistance, MaxDistance);
}

void OrbitCamera::Dolly(float WheelDelta, const Vec3& OrbitPoint) {
  // scaled off the orbit range (itself from the globe's radius, see
  // RenderSystem::ConfigureViewPortForGlobe) rather than a flat number, so a
  // notch is the same share of the range on any size of planet
  constexpr float kZoomSensitivityFraction = 0.1f;
  const float Sensitivity =
      (MaxDistance - MinDistance) * kZoomSensitivityFraction;
  Zoom(-WheelDelta * Sensitivity);
  Place(OrbitPoint);
}

void OrbitCamera::Place(const Vec3& OrbitPoint) {
  CameraPosition =
      OrbitPoint + CameraOrientation.Rotate(Vec3(0.f, 0.f, OrbitDistance));
}

// as Ogre's Math::makeViewMatrix: the transposed rotation, and the position
// taken through it
Mat4 OrbitCamera::View() const {
  float Rot[3][3];
  CameraOrientation.ToRotationMatrix(Rot);
  Mat4 V = Mat4::Identity();
  for (int Row = 0; Row < 3; ++Row) {
    for (int Col = 0; Col < 3; ++Col) {
      V.M[Row][Col] = Rot[Col][Row];
    }
  }
  const Vec3& P = CameraPosition;
  for (int Row = 0; Row < 3; ++Row) {
    V.M[Row][3] =
        -(V.M[Row][0] * P.x + V.M[Row][1] * P.y + V.M[Row][2] * P.z);
  }
  return V;
}

// as Ogre's Frustum builds a perspective projection with no frustum offset:
// the near plane's extents from the field of view, then the usual matrix
Mat4 OrbitCamera::Projection(float Aspect) const {
  const float TanY = std::tan(kFieldOfViewY * 0.5f);
  const float TanX = TanY * Aspect;
  const float HalfW = TanX * NearDistance;
  const float HalfH = TanY * NearDistance;
  const float Left = -HalfW, Right = HalfW, Bottom = -HalfH, Top = HalfH;

  const float InvW = 1.f / (Right - Left);
  const float InvH = 1.f / (Top - Bottom);
  const float InvD = 1.f / (FarDistance - NearDistance);

  Mat4 P;
  P.M[0][0] = 2.f * NearDistance * InvW;
  P.M[0][2] = (Right + Left) * InvW;
  P.M[1][1] = 2.f * NearDistance * InvH;
  P.M[1][2] = (Top + Bottom) * InvH;
  P.M[2][2] = -(FarDistance + NearDistance) * InvD;
  P.M[2][3] = -2.f * (FarDistance * NearDistance) * InvD;
  P.M[3][2] = -1.f;
  return P;
}
