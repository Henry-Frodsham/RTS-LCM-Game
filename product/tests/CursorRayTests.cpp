// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <OGRE/Ogre.h>

#include "CursorRay.h"
#include "Globe.h"
#include "InputDevice.h"
#include "OgreConversions.h"
#include "OgreReference.h"
#include "OrbitCamera.h"
#include "RenderSystem.h"
#include "ViewPortController.h"

// an instance builds its cursor ray from a snapshot of its camera, on its own
// thread, instead of sending the cursor to the render thread and waiting for
// the ray to come back. these check the snapshot gives the ray the camera
// itself would have, and that RenderSystem hands each player their own

namespace {
// points across the viewport: centre, corners, and somewhere off-centre
const float kScreenPoints[][2] = {{0.5f, 0.5f}, {0.f, 0.f}, {1.f, 1.f},
                                  {0.f, 1.f},   {1.f, 0.f}, {0.23f, 0.71f}};

// the same ray, to the bit
void CheckSameRay(const SimRay& Ours, const SimRay& Theirs) {
  CHECK(Ours.Origin == Theirs.Origin);
  CHECK(Ours.Direction == Theirs.Direction);
}

// the camera OgreReference.h's rays and box planes were taken from, drawn
// at the same aspect ratio
CameraSnapshot ReferenceSnapshot() {
  OrbitCamera Camera;
  Camera.SetClipDistances(0.1f, 1000.f);
  Camera.SetDistanceLimits(1.f, 100.f);
  Camera.Init(Vec3::Zero(), 5.f);
  Camera.Orbit(0.8f, -0.3f, Vec3::Zero());
  return ViewPortController::SnapshotOf(Camera, 1.5f);
}

ViewPortController* OrbitingViewport(float Distance) {
  RenderSystem* RS = &RenderSystem::GetInstance();
  RS->Init();
  ViewPortController* Viewport = RS->CreateViewPort();
  Viewport->SetOrbitDistanceLimits(1.f, 100.f);
  Viewport->InitOrbitCamera(Ogre::Vector3(0.f, 0.f, 0.f), Distance);
  // turned off the axes, so every entry of the matrix plays a part
  Viewport->MoveCameraOrbitingPoint2DMotion(Ogre::Vector2f(0.8f, -0.3f),
                                            Ogre::Vector3f(0.f, 0.f, 0.f));
  return Viewport;
}

const Globe& SmallGlobe() {
  static const Globe* Built = [] {
    Globe* G = new Globe();
    G->Generate(3, 77);
    return G;
  }();
  return *Built;
}
}  // namespace

TEST_CASE("CameraSnapshot - a ray through the viewport is the one the Ogre "
         "camera built, bit for bit") {
  const CameraSnapshot Snapshot = ReferenceSnapshot();
  for (int Index = 0; Index < 6; ++Index) {
    const float* Point = kScreenPoints[Index];
    CAPTURE(Point[0]);
    CAPTURE(Point[1]);
    const OgreReference::Ray& Theirs = OgreReference::kRays[Index];
    CheckSameRay(Snapshot.RayThrough(Point[0], Point[1]),
                 SimRay(Vec3(Theirs.Origin[0], Theirs.Origin[1],
                             Theirs.Origin[2]),
                        Vec3(Theirs.Direction[0], Theirs.Direction[1],
                             Theirs.Direction[2])));
  }
}

TEST_CASE("CameraSnapshot - records where the camera is") {
  ViewPortController* Viewport = OrbitingViewport(5.f);
  const CameraSnapshot Snapshot = Viewport->TakeCameraSnapshot();

  CHECK(Snapshot.Position == ToSim(Viewport->GetCameraPosition()));
}

TEST_CASE("CameraSnapshot - a box's volume has the planes the Ogre camera "
         "gave it") {
  const CameraSnapshot Snapshot = ReferenceSnapshot();

  // corners in each order a drag can sweep them
  const float Boxes[][4] = {{0.2f, 0.3f, 0.7f, 0.9f},
                            {0.7f, 0.9f, 0.2f, 0.3f},
                            {0.f, 0.f, 1.f, 1.f},
                            {0.45f, 0.1f, 0.5f, 0.15f}};
  for (int BoxIndex = 0; BoxIndex < 4; ++BoxIndex) {
    const float* Box = Boxes[BoxIndex];
    const ScreenBoxVolume Ours =
        Snapshot.BoxVolume(Box[0], Box[1], Box[2], Box[3]);
    for (size_t Index = 0; Index < 5; ++Index) {
      CAPTURE(Box[0]);
      CAPTURE(Box[1]);
      CAPTURE(Index);
      // not to the bit: Ogre's side planes went through the camera's
      // position as it held it, ours through the snapshot's copy, and the
      // near plane comes from a different route to the same place
      const OgreReference::Plane& Theirs =
          OgreReference::kBoxPlanes[BoxIndex][Index];
      const SimPlane& Plane = Ours.Planes[Index];
      CHECK(Plane.Normal.x == doctest::Approx(Theirs.Normal[0]).epsilon(1e-4));
      CHECK(Plane.Normal.y == doctest::Approx(Theirs.Normal[1]).epsilon(1e-4));
      CHECK(Plane.Normal.z == doctest::Approx(Theirs.Normal[2]).epsilon(1e-4));
      CHECK(Plane.D == doctest::Approx(Theirs.D).epsilon(1e-4));
    }
  }
}

TEST_CASE("RenderSystem - a published camera is found by the device that "
         "controls its viewport, and builds that camera's rays") {
  ViewPortController* Viewport = OrbitingViewport(6.f);
  // static, so no earlier test's device can have had the same address
  static InputDevice Controlling(nullptr, InputDeviceType::KBM);
  Viewport->RegisterControllingDevice(&Controlling);

  RenderSystem& RS = RenderSystem::GetInstance();
  RS.PublishCameraSnapshots();

  CameraSnapshot Snapshot;
  REQUIRE(RS.TryGetCameraSnapshot(&Controlling, &Snapshot));
  CheckSameRay(Snapshot.RayThrough(0.3f, 0.6f),
               Viewport->TakeCameraSnapshot().RayThrough(0.3f, 0.6f));
}

TEST_CASE("RenderSystem - a device no viewport answers to has no camera") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  static InputDevice Nobody(nullptr, InputDeviceType::CONTROLLER);
  RS.PublishCameraSnapshots();

  CameraSnapshot Snapshot;
  CHECK_FALSE(RS.TryGetCameraSnapshot(&Nobody, &Snapshot));
  CHECK_FALSE(RS.TryGetCameraSnapshot(nullptr, &Snapshot));
}

TEST_CASE("RenderSystem - a camera that moves keeps its last published "
         "snapshot until the next one, so a ray matches what was drawn") {
  ViewPortController* Viewport = OrbitingViewport(6.f);
  static InputDevice Mover(nullptr, InputDeviceType::KBM);
  Viewport->RegisterControllingDevice(&Mover);

  RenderSystem& RS = RenderSystem::GetInstance();
  RS.PublishCameraSnapshots();
  const SimRay Drawn = Viewport->TakeCameraSnapshot().RayThrough(0.5f, 0.5f);

  Viewport->MoveCameraOrbitingPoint2DMotion(Ogre::Vector2f(0.4f, 0.4f),
                                            Ogre::Vector3f(0.f, 0.f, 0.f));
  REQUIRE(Viewport->TakeCameraSnapshot().RayThrough(0.5f, 0.5f).Origin !=
          Drawn.Origin);

  CameraSnapshot Snapshot;
  REQUIRE(RS.TryGetCameraSnapshot(&Mover, &Snapshot));
  CheckSameRay(Snapshot.RayThrough(0.5f, 0.5f), Drawn);

  RS.PublishCameraSnapshots();
  REQUIRE(RS.TryGetCameraSnapshot(&Mover, &Snapshot));
  CheckSameRay(Snapshot.RayThrough(0.5f, 0.5f),
               Viewport->TakeCameraSnapshot().RayThrough(0.5f, 0.5f));
}

TEST_CASE("CastWorldRayAtGlobe - with the globe at the origin, the same hit "
         "as Globe::CastRay") {
  const Globe& G = SmallGlobe();
  const SimRay Ray(Vec3(0.3f, 0.2f, 4.f), Vec3(0.f, 0.f, -1.f));

  const GlobeRayHit Ours = CastWorldRayAtGlobe(G, Ray);
  const GlobeRayHit Direct = G.CastRay(Ray);
  REQUIRE(Ours.DidHit);
  CHECK(Ours.HitPoint == Direct.HitPoint);
  CHECK(Ours.TileID == Direct.TileID);
  CHECK(Ours.HitBiome == Direct.HitBiome);
}

TEST_CASE("CastWorldRayAtGlobe - a globe drawn off the origin is hit where "
         "it is drawn, and the hit comes back in world space") {
  Globe Moved = SmallGlobe();
  const Vec3 Centre(10.f, -2.f, 3.f);
  Moved.SetTransform(Centre, SmallGlobe().GetRadius());

  // a ray in the globe's own frame, and the same ray where the render side
  // draws it - one Center further out
  const SimRay Local(Centre + Vec3(0.3f, 0.2f, 4.f), Vec3(0.f, 0.f, -1.f));
  const SimRay World(Local.Origin + Centre, Local.Direction);

  const GlobeRayHit InLocal = Moved.CastRay(Local);
  const GlobeRayHit InWorld = CastWorldRayAtGlobe(Moved, World);
  REQUIRE(InLocal.DidHit);
  REQUIRE(InWorld.DidHit);
  CHECK(InWorld.TileID == InLocal.TileID);
  // not to the bit: the world ray's origin has Centre added and taken away
  // again, which rounds
  const Vec3 Expected = InLocal.HitPoint + Centre;
  CHECK(InWorld.HitPoint.x == doctest::Approx(Expected.x).epsilon(1e-5));
  CHECK(InWorld.HitPoint.y == doctest::Approx(Expected.y).epsilon(1e-5));
  CHECK(InWorld.HitPoint.z == doctest::Approx(Expected.z).epsilon(1e-5));
}

TEST_CASE("CastWorldRayAtGlobe - a ray that misses reports no hit") {
  const SimRay Away(Vec3(0.f, 0.f, 4.f), Vec3(0.f, 0.f, 1.f));
  CHECK_FALSE(CastWorldRayAtGlobe(SmallGlobe(), Away).DidHit);
}
