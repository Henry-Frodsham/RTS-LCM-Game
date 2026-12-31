// Copyright (c) 2026 Henry Frodsham
#pragma once
#include "engine/render/BgfxInclude.h"

// bgfx is one context per process, started by bgfx::init and ended by
// bgfx::shutdown. RenderSystem holds it for the life of the game, and the
// shader tests want one of their own, which in a test run may be started
// before or after RenderSystem's. this counts who is using it, so the first
// to ask starts it and the last to finish ends it. main thread only, as
// bgfx itself is
namespace BgfxDevice {
// starts bgfx with Init unless it is running already, and counts one more
// user either way. a user who joins a running context gets it as it was
// started, whatever backend Init asks for. false, counting nobody, if bgfx
// would not start
bool Acquire(const bgfx::Init& Init);

// one user is done with it. the last shuts bgfx down
void Release();

bool IsRunning();
}  // namespace BgfxDevice
