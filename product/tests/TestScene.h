// Copyright (c) 2026 Henry Frodsham
#pragma once
#include "render/RenderSystem.h"
#include "render/WorldScene.h"

// the scene the tests' one renderer draws
inline WorldScene& TestScene() {
  return *RenderSystem::GetInstance().GetScene();
}
