// Copyright (c) 2026 Henry Frodsham
#pragma once
#include "engine/render/RenderSystem.h"
#include "render/WorldScene.h"

// set by TestsMain.cpp before any test runs
inline WorldScene*& TestScenePointer() {
  static WorldScene* Scene = nullptr;
  return Scene;
}

// the scene the tests' one renderer draws
inline WorldScene& TestScene() { return *TestScenePointer(); }
