// Copyright (c) 2026 Henry Frodsham
#pragma once
// bx wants to be told whether it was built for debugging, and vcpkg's static
// bgfx was built debug in Debug and release in Release, matching the CRT
#ifndef BX_CONFIG_DEBUG
#ifdef _DEBUG
#define BX_CONFIG_DEBUG 1
#else
#define BX_CONFIG_DEBUG 0
#endif
#endif
#include <bgfx/bgfx.h>
