// Copyright (c) 2026 Henry Frodsham
#include "engine/render/BgfxDevice.h"

namespace {
int Users = 0;
}  // namespace

namespace BgfxDevice {
bool Acquire(const bgfx::Init& Init) {
  if (Users == 0 && !bgfx::init(Init)) {
    return false;
  }
  ++Users;
  return true;
}

void Release() {
  if (Users == 0) {
    return;
  }
  if (--Users == 0) {
    bgfx::shutdown();
  }
}

bool IsRunning() { return Users > 0; }
}  // namespace BgfxDevice
