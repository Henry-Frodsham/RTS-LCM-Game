// Copyright (c) 2025 Henry Frodsham
#include <doctest/doctest.h>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/render/ViewPortController.h"

TEST_CASE("ViewPortController - a new viewport is the whole window") {
  ViewPortController Obj(800, 600);
  CHECK(Obj.GetViewPortDimensions() == std::vector<float>{0.f, 0.f, 1.f, 1.f});
  CHECK(Obj.GetActualDimensions() == std::vector<int>{800, 600});
  CHECK(Obj.Aspect() == doctest::Approx(800.f / 600.f));
}

TEST_CASE("ViewPortController - a new camera faces its point square on") {
  RenderSystem* RS = &RenderSystem::GetInstance();
  RS->Init();
  ViewPortController* Obj = RS->CreateViewPort();
  CHECK(Obj->GetCameraAngle() == std::vector<float>{0.f, 0.f, 0.f});
}

TEST_CASE("ViewPortController - change dimensions") {
  RenderSystem* RS = &RenderSystem::GetInstance();
  RS->Init();
  ViewPortController* Obj = RS->CreateViewPort();
  Obj->ChangeViewPortDimensions(1.f, 1.f, 1.f, 1.f);
  CHECK(Obj->GetViewPortDimensions() == std::vector<float>{1.f, 1.f, 1.f, 1.f});
}

TEST_CASE("ViewPortController - the viewer is the instance until the game "
          "gives it a player id") {
  ViewPortController Obj(800, 600);
  CHECK_EQ(Obj.GetInstanceNumber(), 0);
  CHECK_EQ(Obj.GetViewerPlayerId(), 0);  // the unclaimed menu viewport

  Obj.RegisterControllingDevice(nullptr, 2);
  CHECK_EQ(Obj.GetInstanceNumber(), 2);
  CHECK_EQ(Obj.GetViewerPlayerId(), 2);

  // a guest's second seat in a match, say: its overlays keep their names
  Obj.SetViewerPlayerId(11);
  CHECK_EQ(Obj.GetInstanceNumber(), 2);
  CHECK_EQ(Obj.GetViewerPlayerId(), 11);
}
