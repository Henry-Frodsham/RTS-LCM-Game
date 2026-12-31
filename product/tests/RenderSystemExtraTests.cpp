// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <vector>

#include "TestScene.h"
#include "engine/render/RenderSystem.h"
#include "sim/UnitRenderEvent.h"

TEST_CASE("RenderSystem - GetPrimaryViewport returns a usable viewport "
         "after Init") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  CHECK(RS.GetPrimaryViewport() != nullptr);
}

TEST_CASE("RenderSystem - CreateViewPort returns a distinct viewport each "
         "call") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  ViewPortController* First = RS.CreateViewPort();
  ViewPortController* Second = RS.CreateViewPort();
  CHECK(First != Second);
}

TEST_CASE("RenderSystem - GetRenderWindowDimensions returns positive width "
         "and height") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  std::vector<float> Dims = RS.GetRenderWindowDimensions();
  REQUIRE(Dims.size() == 2);
  CHECK(Dims[0] > 0.f);
  CHECK(Dims[1] > 0.f);
}

TEST_CASE("WorldScene - a road is previewed as wide as it is once laid, and "
          "narrower than the way a unit would walk") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  constexpr int kOwner = 7431;
  const Vec3 Up(0.f, 1.f, 0.f);
  const Vec3 From(0.f, 1.f, 0.f);
  const Vec3 To(0.1f, 1.f, 0.f);
  const auto PreviewWidth = [&](bool Road) {
    RS.RenderQueue->Enqueue(
        UpdatePathPreviewEvent({From, To}, true, kOwner, Road));
    RS.RenderQueue->Dispatch();
    const PathPreviewObject* Preview = TestScene().GetPathPreview(kOwner);
    REQUIRE(Preview != nullptr);
    REQUIRE_EQ(Preview->Strip.size(), 4u);
    return (Preview->Strip[1] - Preview->Strip[0]).Length();
  };
  CHECK(TestScene().GetRoads(kOwner) == nullptr);
  std::vector<GroundPoint> Stretch(2);
  Stretch[0].Position = From;
  Stretch[0].Up = Up;
  Stretch[1].Position = To;
  Stretch[1].Up = Up;
  RS.RenderQueue->Enqueue(RoadsLaidEvent({Stretch}, kOwner));
  RS.RenderQueue->Dispatch();
  const std::vector<std::vector<Vec3>>* Laid = TestScene().GetRoads(kOwner);
  REQUIRE(Laid != nullptr);
  REQUIRE_EQ(Laid->size(), 1u);
  const float LaidWidth = (Laid->front()[1] - Laid->front()[0]).Length();

  CHECK_GT(LaidWidth, 0.f);
  CHECK(PreviewWidth(true) == doctest::Approx(LaidWidth));
  CHECK_GT(PreviewWidth(false), LaidWidth);

  RS.RenderQueue->Enqueue(UpdatePathPreviewEvent({}, false, kOwner));
  RS.RenderQueue->Enqueue(RoadsLaidEvent({}, 0, true));
  RS.RenderQueue->Dispatch();
}
