// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>

#include "render/RenderSystem.h"

// where the game's meshes are, for MeshAssetPath
inline constexpr const char* kMeshFolder = "resources/globe/mesh";

// what this game asks of the renderer, for RenderSystem::Configure
inline RendererSetup SceneSetup() {
  RendererSetup Setup;
  // every selected unit's facing arrow (60 vertices) goes in the scratch
  // space once per viewport, so bgfx's 6 MB default runs out at about 2000
  // units in four viewports
  Setup.ScratchBytes = 32 << 20;
  Setup.MeshFolder = kMeshFolder;
  return Setup;
}
