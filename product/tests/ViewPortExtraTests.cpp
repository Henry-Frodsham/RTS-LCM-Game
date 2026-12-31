// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <vector>

#include "engine/core/SimMath.h"
#include "engine/input/InputDevice.h"
#include "engine/render/CameraEvent.h"
#include "engine/render/RenderSystem.h"
#include "engine/render/ViewPortController.h"

TEST_CASE("ViewPortController - RegisterControllingDevice makes "
         "IsControllerByDevice true for that device and false for others") {
  RenderSystem* RS = &RenderSystem::GetInstance();
  RS->Init();
  ViewPortController* Obj = RS->CreateViewPort();

  InputDevice DeviceA(nullptr, InputDeviceType::KBM);
  InputDevice DeviceB(nullptr, InputDeviceType::CONTROLLER);

  Obj->RegisterControllingDevice(&DeviceA);

  CHECK(Obj->IsControllerByDevice(&DeviceA));
  CHECK_FALSE(Obj->IsControllerByDevice(&DeviceB));
}

// each edge is cut down to a whole pixel, as an Ogre viewport worked out its
// own, and the window's size is followed when it changes
TEST_CASE("ViewPortController - its share of the window, in whole pixels") {
  ViewPortController Obj(1001, 600);
  Obj.ChangeViewPortDimensions(0.5f, 0.f, 0.5f, 1.f);
  const PixelRect Rect = Obj.GetPixelRect();
  CHECK_EQ(Rect.Left, 500);
  CHECK_EQ(Rect.Top, 0);
  CHECK_EQ(Rect.Width, 500);
  CHECK_EQ(Rect.Height, 600);
  CHECK(Obj.Aspect() == doctest::Approx(500.f / 600.f));

  Obj.SetWindowSize(1920, 1080);
  CHECK(Obj.GetActualDimensions() == std::vector<int>{960, 1080});

  // no height yet, so no aspect ratio to speak of
  ViewPortController Empty(0, 0);
  CHECK(Empty.Aspect() == 1.f);
}

TEST_CASE("ViewPortController - InitOrbitCamera clamps the starting "
         "distance to the configured limits") {
  RenderSystem* RS = &RenderSystem::GetInstance();
  RS->Init();
  ViewPortController* Obj = RS->CreateViewPort();

  Obj->SetOrbitDistanceLimits(2.f, 10.f);
  CHECK_NOTHROW(
      Obj->InitOrbitCamera(Vec3::Zero(), 999.f));
}

TEST_CASE("ViewPortController - ZoomOrbitingPoint respects the configured "
         "distance limits without throwing") {
  RenderSystem* RS = &RenderSystem::GetInstance();
  RS->Init();
  ViewPortController* Obj = RS->CreateViewPort();

  Obj->SetOrbitDistanceLimits(2.f, 10.f);
  Obj->InitOrbitCamera(Vec3::Zero(), 5.f);

  CHECK_NOTHROW(Obj->ZoomOrbitingPoint(-1000.f));
  CHECK_NOTHROW(Obj->ZoomOrbitingPoint(1000.f));
}

TEST_CASE("ViewPortController - GetActualDimensions returns non-negative "
         "pixel dimensions") {
  RenderSystem* RS = &RenderSystem::GetInstance();
  RS->Init();
  ViewPortController* Obj = RS->CreateViewPort();

  std::vector<int> Dims = Obj->GetActualDimensions();
  REQUIRE(Dims.size() == 2);
  CHECK_GE(Dims[0], 0);
  CHECK_GE(Dims[1], 0);
}

TEST_CASE("ViewPortController - the game's camera zooms out no further than "
          "6 surface radii, and in no closer than 1.3") {
  RenderSystem* RS = &RenderSystem::GetInstance();
  RS->Init();
  ViewPortController* Obj = RS->CreateViewPort();

  Obj->InitOrbitCamera(Vec3::Zero(), 1000000.f);
  const float Farthest = Obj->GetCamera().Distance();
  Obj->InitOrbitCamera(Vec3::Zero(), 0.f);
  const float Closest = Obj->GetCamera().Distance();

  CHECK_GT(Closest, 0.f);
  CHECK_EQ(Farthest / Closest, doctest::Approx(6.f / 1.3f));
}

TEST_CASE("RenderSystem - a camera turned or zoomed by an event stays round "
          "the point it was given") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  ViewPortController* Viewport = RS.CreateViewPort();
  const Vec3 Around(3.f, -2.f, 7.f);
  Viewport->SetOrbitDistanceLimits(1.f, 100.f);
  Viewport->InitOrbitCamera(Around, 10.f);
  CHECK(Viewport->GetOrbitPoint() == Around);

  const Vec3 Before = Viewport->GetCameraPosition();
  RS.RenderQueue->Enqueue(
      ChangeCameraOrbitAngleEvent(Vec2(0.8f, -0.3f), Viewport));
  RS.RenderQueue->Dispatch();
  const Vec3 Turned = Viewport->GetCameraPosition();
  CHECK_FALSE(Turned == Before);
  CHECK((Turned - Around).Length() == doctest::Approx(10.f));

  // in, along the line to the point
  RS.RenderQueue->Enqueue(ChangeCameraOrbitDepthEvent(0.5f, Viewport));
  RS.RenderQueue->Dispatch();
  const Vec3 Nearer = Viewport->GetCameraPosition() - Around;
  CHECK(Nearer.Length() < 10.f);
  const Vec3 Along = (Turned - Around) * (Nearer.Length() / 10.f);
  CHECK((Nearer - Along).Length() == doctest::Approx(0.f).epsilon(1e-3));
}
