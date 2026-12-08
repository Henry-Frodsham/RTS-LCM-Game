// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>

// query flags a unit's mesh is created with. plain integers so the
// simulation can name them without including Ogre
namespace RenderQueryFlags {
constexpr uint32_t kGlobe = 1u << 0;
constexpr uint32_t kSelectableUnit = 1u << 1;
constexpr uint32_t kDecoration = 1u << 2;
}  // namespace RenderQueryFlags
