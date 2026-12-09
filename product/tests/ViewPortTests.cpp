// Copyright (c) 2025 Henry Frodsham
#include <doctest/doctest.h>
#include <vector>

#include "RenderSystem.h"
#include "ViewPortController.h"

TEST_CASE("ViewPortController - constructor") {
  CHECK_NOTHROW(ViewPortController Obj{nullptr});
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
