// Copyright (c) 2025 Henry Frodsham
#include <doctest/doctest.h>
#include <vector>

#include "RenderSystem.h"
#include "ViewPortController.h"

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
