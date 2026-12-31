// Copyright (c) 2026 Henry Frodsham
#pragma once
#include "engine/core/EventBus.h"
#include "engine/render/BgfxInclude.h"
#include "engine/render/ViewPortController.h"

// what a game draws under the UI. RenderSystem owns one (SetScene) and calls
// it at each point in a frame, all on the main thread
class SceneLayer {
 public:
  virtual ~SceneLayer() = default;

  // subscribes to its own events on the render bus. run once, when the
  // renderer is otherwise ready: there are overlays by now
  virtual void Listen(EventBus* RenderBus) = 0;
  // bgfx is running and its shaders are loaded. never run without a GPU
  virtual void OnGpuReady() = 0;
  virtual void OnViewPortCreated(ViewPortController* ViewPort) = 0;
  // once a frame, after the render queue is drained
  virtual void Update(float TickAlpha) = 0;
  // takes what has changed to the GPU, before anything is drawn
  virtual void Upload() = 0;
  // draws to View and no other: it is ViewPort's, set to its camera, and
  // draws in the order things are submitted
  virtual void Draw(const ViewPortController& ViewPort, bgfx::ViewId View) = 0;
  // once the frame is drawn, or would have been without a GPU
  virtual void OnFrameDrawn() = 0;
  // the renderer is shutting down: finishes any work of its own still
  // running, and frees what it has on the GPU. nothing is called after it
  virtual void ReleaseGpu() = 0;
};
