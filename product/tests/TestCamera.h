// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cmath>

#include "engine/core/CameraSnapshot.h"
#include "engine/core/SimMath.h"

// a camera snapshot as RenderSystem would publish it, for a camera at Eye
// looking at Target, with no renderer behind it. UpHint says roughly which
// way is up on screen and must not be along the line of sight. the
// projection is the one Ogre makes for a perspective camera: FovY across
// the viewport's height, Aspect its width over its height.
//
// built from the two inverses directly, since both have a closed form: the
// view matrix is a rotation and a translation, and the projection is the
// symmetric frustum (OpenGL style, which Ogre uses)
inline CameraSnapshot CameraLookingAt(const Vec3& Eye, const Vec3& Target,
                                      const Vec3& UpHint, float FovY = 0.8f,
                                      float Aspect = 1.f, float Near = 0.01f,
                                      float Far = 100.f) {
  // the camera's own axes in the world: it looks down its -Z
  const Vec3 Back = (Eye - Target).Normalised();
  const Vec3 Right = UpHint.Cross(Back).Normalised();
  const Vec3 Up = Back.Cross(Right);

  // the view matrix's inverse: camera space back into the world
  const float CameraToWorld[4][4] = {{Right.x, Up.x, Back.x, Eye.x},
                                     {Right.y, Up.y, Back.y, Eye.y},
                                     {Right.z, Up.z, Back.z, Eye.z},
                                     {0.f, 0.f, 0.f, 1.f}};

  // the projection's inverse: normalised device coordinates back into
  // camera space. the projection is
  //   [1/(Aspect T), 0, 0, 0]
  //   [0, 1/T, 0, 0]
  //   [0, 0, C, D]
  //   [0, 0, -1, 0]
  // with T = tan(FovY / 2), C = -(Far + Near) / (Far - Near) and
  // D = -2 Far Near / (Far - Near)
  const float T = std::tan(FovY * 0.5f);
  const float C = -(Far + Near) / (Far - Near);
  const float D = -2.f * Far * Near / (Far - Near);
  const float DeviceToCamera[4][4] = {{Aspect * T, 0.f, 0.f, 0.f},
                                      {0.f, T, 0.f, 0.f},
                                      {0.f, 0.f, 0.f, -1.f},
                                      {0.f, 0.f, 1.f / D, C / D}};

  // and the two forward: the view takes the world into camera space, the
  // projection camera space to the device
  const float WorldToCamera[4][4] = {
      {Right.x, Right.y, Right.z, -Right.Dot(Eye)},
      {Up.x, Up.y, Up.z, -Up.Dot(Eye)},
      {Back.x, Back.y, Back.z, -Back.Dot(Eye)},
      {0.f, 0.f, 0.f, 1.f}};
  const float CameraToDevice[4][4] = {{1.f / (Aspect * T), 0.f, 0.f, 0.f},
                                      {0.f, 1.f / T, 0.f, 0.f},
                                      {0.f, 0.f, C, D},
                                      {0.f, 0.f, -1.f, 0.f}};

  CameraSnapshot Snapshot;
  for (int Row = 0; Row < 4; ++Row) {
    for (int Column = 0; Column < 4; ++Column) {
      float Inverse = 0.f;
      float Forward = 0.f;
      for (int K = 0; K < 4; ++K) {
        Inverse += CameraToWorld[Row][K] * DeviceToCamera[K][Column];
        Forward += CameraToDevice[Row][K] * WorldToCamera[K][Column];
      }
      Snapshot.InverseViewProjection[Row][Column] = Inverse;
      Snapshot.ViewProjection[Row][Column] = Forward;
    }
  }
  Snapshot.Aspect = Aspect;
  Snapshot.Position = Eye;
  return Snapshot;
}
