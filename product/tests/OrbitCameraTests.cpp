// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <OGRE/Ogre.h>

#include "OgreConversions.h"
#include "OgreReference.h"
#include "OrbitCamera.h"
#include "RenderSystem.h"
#include "ViewPortController.h"

// the camera's matrices are what Ogre drew with before: an Ogre camera on a
// scene node turned by yaw then pitch, with Ogre's own field of view and the
// same clip planes and aspect ratio (kept in OgreReference.h). bgfx draws
// with these same matrices, so these pin them to what the game has always
// looked like

namespace {
// a matrix from OgreReference.h, row by row, against one of ours
void CheckSameMatrix(const Mat4& Ours, const float (&Theirs)[16]) {
  for (int Row = 0; Row < 4; ++Row) {
    for (int Column = 0; Column < 4; ++Column) {
      CAPTURE(Row);
      CAPTURE(Column);
      CHECK(Ours.M[Row][Column] ==
            doctest::Approx(Theirs[Row * 4 + Column]).epsilon(1e-5));
    }
  }
}

OrbitCamera Orbiting(float Yaw, float Pitch) {
  OrbitCamera Camera;
  Camera.SetClipDistances(0.1f, 1000.f);
  Camera.SetDistanceLimits(2.1f, 6.3f);
  Camera.Init(Vec3::Zero(), 2.352f);
  Camera.Orbit(Yaw, Pitch, Vec3::Zero());
  return Camera;
}
}  // namespace

TEST_CASE("OrbitCamera - its view and projection are the ones an Ogre "
         "camera at the same place built") {
  const float Turns[][2] = {{0.f, 0.f}, {0.8f, -0.3f}, {-2.4f, 1.2f},
                            {3.9f, 0.7f}};
  int Case = 0;
  for (const auto& Turn : Turns) {
    for (float Aspect : {16.f / 9.f, 0.75f, 1.f}) {
      CAPTURE(Turn[0]);
      CAPTURE(Turn[1]);
      CAPTURE(Aspect);
      const OrbitCamera Ours = Orbiting(Turn[0], Turn[1]);
      const OgreReference::Camera& Theirs = OgreReference::kCameras[Case++];
      CheckSameMatrix(Ours.View(), Theirs.View);
      CheckSameMatrix(Ours.Projection(Aspect), Theirs.Projection);
      CHECK(Ours.Position().x == doctest::Approx(Theirs.Position[0]));
      CHECK(Ours.Position().y == doctest::Approx(Theirs.Position[1]));
      CHECK(Ours.Position().z == doctest::Approx(Theirs.Position[2]));
    }
  }
}

TEST_CASE("OrbitCamera - starts facing the point from +z, at a distance "
         "inside its limits") {
  OrbitCamera Camera;
  Camera.SetDistanceLimits(2.f, 10.f);
  Camera.Init(Vec3(1.f, 2.f, 3.f), 999.f);
  CHECK(Camera.Distance() == 10.f);
  CHECK(Camera.Position() == Vec3(1.f, 2.f, 13.f));

  // the point is straight ahead, down the camera's -z
  const Vec3 Eye = Camera.View().TransformPoint(Vec3(1.f, 2.f, 3.f));
  CHECK(Eye.x == doctest::Approx(0.f));
  CHECK(Eye.y == doctest::Approx(0.f));
  CHECK(Eye.z == doctest::Approx(-10.f));
}

TEST_CASE("OrbitCamera - pitch stops short of straight up or down, and the "
         "orbit keeps its distance") {
  OrbitCamera Camera = Orbiting(0.f, -100.f);
  CHECK(Camera.Pitch() == doctest::Approx(OrbitCamera::kPitchLimit));
  CHECK(Camera.Position().Length() == doctest::Approx(2.352f));

  Camera.Orbit(0.f, 200.f, Vec3::Zero());
  CHECK(Camera.Pitch() == doctest::Approx(-OrbitCamera::kPitchLimit));
}

TEST_CASE("OrbitCamera - a scroll notch moves a tenth of the zoom range, in "
         "for a positive one, and stops at the limits") {
  OrbitCamera Camera;
  Camera.SetDistanceLimits(2.f, 12.f);
  Camera.Init(Vec3::Zero(), 7.f);

  Camera.Dolly(1.f, Vec3::Zero());
  CHECK(Camera.Distance() == doctest::Approx(6.f));
  CHECK(Camera.Position().z == doctest::Approx(6.f));

  Camera.Dolly(-100.f, Vec3::Zero());
  CHECK(Camera.Distance() == doctest::Approx(12.f));
}

TEST_CASE("Mat4 - a matrix times its inverse is the identity") {
  const OrbitCamera Camera = Orbiting(0.8f, -0.3f);
  const Mat4 ViewProjection = Camera.ViewProjection(1.5f);
  const Mat4 Product = ViewProjection * ViewProjection.Inverse();
  for (int Row = 0; Row < 4; ++Row) {
    for (int Column = 0; Column < 4; ++Column) {
      CHECK(Product.M[Row][Column] ==
            doctest::Approx(Row == Column ? 1.f : 0.f).epsilon(1e-4));
    }
  }
}

TEST_CASE("ViewPortController - a point the orbit camera looks at projects "
         "to the centre, and the centre's cursor ray goes through it") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  ViewPortController* Viewport = RS.CreateViewPort();
  Viewport->SetOrbitDistanceLimits(1.f, 100.f);
  Viewport->InitOrbitCamera(Ogre::Vector3::ZERO, 5.f);
  Viewport->MoveCameraOrbitingPoint2DMotion(Ogre::Vector2f(0.8f, -0.3f),
                                            Ogre::Vector3f::ZERO);

  CHECK(ToSim(Viewport->GetCameraPosition()) ==
        Viewport->GetCamera().Position());

  float X = -1.f;
  float Y = -1.f;
  REQUIRE(Viewport->ProjectToViewport(Ogre::Vector3::ZERO, &X, &Y));
  CHECK(X == doctest::Approx(0.5f));
  CHECK(Y == doctest::Approx(0.5f));

  // the cursor ray through the centre goes through the orbit point
  const SimRay Centre = Viewport->TakeCameraSnapshot().RayThrough(0.5f, 0.5f);
  const Vec3 ToPoint = (Vec3::Zero() - Centre.Origin).Normalised();
  CHECK(ToPoint.Dot(Centre.Direction.Normalised()) ==
        doctest::Approx(1.f).epsilon(1e-5));
}
