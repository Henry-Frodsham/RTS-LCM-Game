// Copyright (c) 2025 Henry Frodsham
#include <doctest/doctest.h>

#include "engine/core/ErrorReporter.h"

// building entities is covered by EntitySpawnTests.cpp, without a renderer.
// the two tests that used to be here built a bare scene node and a bare mesh
// through WorldQueue events that only they sent, and needed Ogre running to
// look for the result
TEST_CASE("ECS - constructor") { CHECK_NOTHROW(ErrorReporter Obj()); }
