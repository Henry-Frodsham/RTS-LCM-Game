// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <SDL3/SDL.h>

#include <filesystem>  // NOLINT(build/c++17)
#include <utility>
#include <iostream>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "engine/render/BgfxInclude.h"
#include "engine/core/ConfigEvent.h"
#include "engine/core/ConfigManager.h"
#include "engine/core/ErrorReporter.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/render/CameraEvent.h"
#include "engine/render/MeshAsset.h"
#include "engine/render/OrbitCamera.h"
#include "engine/render/RenderColours.h"
#include "engine/ui/OverlayController.h"
#include "engine/ui/OverlayEvent.h"
#include "engine/render/RenderTimings.h"
#include "engine/render/RmlUiBackend.h"
#include "engine/render/ScreenShot.h"
#include "engine/render/SceneLayer.h"
#include "engine/render/ShaderLibrary.h"
#include "engine/render/ViewPortController.h"

// the window the game asked for, as VideoSettings has it
struct WindowDescription {
  std::string Name;
  unsigned int Width = 0;
  unsigned int Height = 0;
  bool FullScreen = false;
};

// what a game asks of the renderer before Init (RenderSystem::Configure)
struct RendererSetup {
  // bgfx's space for what is drawn with no buffer of its own, for a frame.
  // 0 is bgfx's default
  uint32_t ScratchBytes = 0;
  // the folder EnsureMeshLoaded reads from (MeshAssetPath)
  std::filesystem::path MeshFolder;
};

// a mesh loaded from its glTF file. the vertices wait in Data until the
// first frame that draws the mesh takes them to the GPU
struct LoadedMesh {
  Vec3 BoundsMin;
  Vec3 BoundsMax;
  // the colour its file gives it, which its owner sees in place of white
  std::optional<Rgba> Tint;
  MeshData Data;
  bgfx::VertexBufferHandle Vertices = BGFX_INVALID_HANDLE;
  bgfx::IndexBufferHandle Indices = BGFX_INVALID_HANDLE;
};

// the game window's close button, as SDL reports it while its events are
// pumped (on the main thread, in InputListener::Update). User is a
// std::pair<SDL_WindowID, bool*>: the bool is set when the window with that id
// asks to close, and nothing else touches it. RenderSystem watches its window
// with this; it is here so it can be tested without closing that window
bool SDLCALL WatchForClose(void* User, SDL_Event* Event);

// the flags for bgfx::setDebug. VideoSettings' DebugFrameStats puts bgfx's
// frame time overlay on screen, in a debug build only: a release build always
// gets none. TimeGpu has the graphics card time each view, in any build
uint32_t BgfxDebugFlags(bool ShowFrameStats, bool TimeGpu = false);

// the times in bgfx's stats, or nothing while it has none: the views aren't
// being timed, no timed frame is finished yet, or the card can't be timed
std::optional<GpuTimings> ReadGpuTimings(const bgfx::Stats& Stats);

// base rendering system in singleton pattern
// SDL makes the window and bgfx draws into it: each viewport's share of the
// window gets the scene (SceneLayer.h) through its own camera, then the overlay
// model drawn over it
class RenderSystem {
 private:
  RenderSystem();
  ~RenderSystem();

  bool IsInit = false;

  // set by Shutdown, so it only ever runs once
  bool HasShutDown = false;

  float DeltaTime;

  std::chrono::steady_clock::time_point LastFrameTime;

  SDL_Window* SDLWindow;

  // set when the window's close button is pressed. the window is hidden,
  // nothing more is drawn, and the app leaves its loop (IsWindowClosed)
  bool WindowClosed = false;
  // SDL is sending typed text, which it only does while an entry is focused
  bool TextInputOn = false;

  std::unique_ptr<OverlayController> OverlayControl;

  ErrorReporter RenderErrorReporter;

  ViewPortController* DefaultViewPort;

  // what is drawn under the UI, or null for nothing
  std::unique_ptr<SceneLayer> Scene;

  WindowDescription RenderWindowSettings;

  std::unique_ptr<EventBus> RenderBus;

  std::unique_ptr<ConfigManager> RenderConfig;

  std::vector<std::unique_ptr<ViewPortController>> ViewPorts;

  // bgfx, and what is drawn with it. Gpu is false when bgfx would not start,
  // in which case nothing is drawn but everything else carries on
  bool Gpu = false;
  bool HiddenWindow = false;
  int BackbufferWidth = 0;
  int BackbufferHeight = 0;
  RendererSetup Setup;
  ShaderLibrary Shaders;
  // the UI, as RmlUi lays it out (RmlUiBackend.h)
  const ShaderProgramId RmlProgram = Shaders.Add({"vs_rml", "fs_rml"});
  bgfx::UniformHandle RmlSampler = BGFX_INVALID_HANDLE;

  // RmlUi, and a context of its own for each viewport, so each player's UI
  // has its own layout, hover and focus. Rml::Shutdown frees the contexts
  RmlUiSystem RmlSystem;
  RmlUiRenderer RmlRenderer;
  bool RmlStarted = false;
  // built up through a frame, and kept as it ends
  RenderTimings Timings;
  bool TimeGpu = false;
  void ApplyDebugFlags();
  std::unordered_map<ViewPortController*, Rml::Context*> UiContexts;
  // the overlays drawn over every viewport
  Rml::Context* SharedUiContext = nullptr;
  // starts RmlUi and loads the UI font. false, reported, if it won't
  bool InitRmlUi();
  bgfx::VertexLayout MeshLayout;
  // bgfx's errors, and the screenshots asked for with RequestScreenShot
  ScreenShotSink ShotSink;
  // every mesh asked for, by name
  std::unordered_map<std::string, LoadedMesh> Meshes;

  // starts bgfx on the window and loads what it draws with. false, reported,
  // if it won't start
  bool InitGpu();
  // the window is a different size: the back buffer and every viewport
  // follow it
  void ResizeTo(int Width, int Height);
  // takes meshes loaded since the last frame to the GPU
  void UploadMeshes();
  // one viewport's scene, then its overlays
  void DrawViewPort(ViewPortController* Controller, bgfx::ViewId SceneView,
                    bgfx::ViewId UiView);
  // one of the UI's RmlUi contexts, drawn over the viewport
  void DrawUiContext(Rml::Context* Context, ViewPortController* Controller,
                     bgfx::ViewId UiView);

  void InitRenderResponsibility();

  void ScaleViewPorts();
  void ChangeCameraOrbit(ChangeCameraOrbitAngleEvent Event);

  void ChangeCameraDepth(ChangeCameraOrbitDepthEvent Event);

  // an options page rewrote VideoSettings - reread it, so a later read is
  // current. nothing here is applied to the window on the spot:
  // resizing it underneath the viewports, overlays and translators that are
  // all laid out against its current size is what a restart is for
  void ReloadConfiguration(ConfigAppliedEvent Event);

 public:
  static RenderSystem& GetInstance();
  // RenderSystem(const RenderSystem&) = delete;
  // RenderSystem& operator=(const RenderSystem&) = delete;

  void Init();

  // before Init, which starts bgfx with it
  void Configure(RendererSetup Wanted) { Setup = std::move(Wanted); }
  // before Init too: what to draw under the UI. without one there is only UI
  void SetScene(std::unique_ptr<SceneLayer> Layer) {
    Scene = std::move(Layer);
  }

  // makes Init's window hidden, and never fullscreen. the tests ask for this
  // before anything starts the renderer: a window that opens takes focus,
  // which takes a fullscreen game or video the user has open out of
  // fullscreen. bgfx draws into a hidden window as it would a shown one
  void UseHiddenWindow() { HiddenWindow = true; }
  // writes what the next frame draws to Path as a PNG, a frame or two later
  // and from bgfx's thread. nothing without a GPU
  void RequestScreenShot(const std::string& Path) {
    if (Gpu) bgfx::requestScreenShot(BGFX_INVALID_HANDLE, Path.c_str());
  }

  // frees the GPU's resources, closes the window and quits SDL. main calls
  // this before it returns: left to the singleton's destructor, it would run
  // among the exit handlers, after the OpenGL driver's own have freed the
  // state bgfx needs to finish its last frame, and crash on Linux. calling it
  // again, or destroying the singleton after it, does nothing more
  void Shutdown();

  RenderSystem(const RenderSystem&) = delete;
  RenderSystem& operator=(const RenderSystem&) = delete;

  std::unique_ptr<EventQueue> RenderQueue;

  ViewPortController* CreateViewPort();

  // TickAlpha is how far the simulation's clock has got into its next tick
  // (SimClock::Alpha), which says where between its last two ticks to draw
  // each unit
  void RenderFrame(float TickAlpha);

  // the overlay controller, for tests to read its model and call its
  // handlers directly rather than through the render queue
  OverlayController* GetOverlayController() { return OverlayControl.get(); }

  // reads MeshName's glTF file (see MeshAsset.h) the first time it's asked
  // for. false, reported, if the file won't load
  bool EnsureMeshLoaded(const std::string& MeshName);

  // a mesh EnsureMeshLoaded has read, or null
  const LoadedMesh* FindMesh(const std::string& MeshName) const;
  // every one it has read, by name
  const std::unordered_map<std::string, LoadedMesh>& GetMeshes() const {
    return Meshes;
  }

  // registers a shader program, before Init loads them
  ShaderProgramId AddProgram(ShaderProgramSource Source) {
    return Shaders.Add(std::move(Source));
  }
  bgfx::ProgramHandle GetProgram(ShaderProgramId Program) const {
    return Shaders.Get(Program);
  }

  SDL_Window* GetSDLWindow();

  // whether the game window's close button has been pressed. the app stops
  // its loop and exits when it has, so the console goes with the window.
  // false before Init and when there never was a window: then there was no
  // close button to press
  bool IsWindowClosed() const { return WindowClosed; }

  WindowDescription GetPrimaryWindowInformation();

  ViewPortController* GetPrimaryViewport();
  std::vector<ViewPortController*> ViewPortList() const;

  // the RmlUi context drawn over Viewport, or null for a viewport this
  // system didn't make. main thread only
  Rml::Context* GetUiContext(ViewPortController* Viewport) const;
  // the context of the overlays drawn over every viewport
  Rml::Context* GetSharedUiContext() const { return SharedUiContext; }
  RmlUiRenderer& GetRmlRenderer() { return RmlRenderer; }

  // where the last frame's render time went. main thread only
  const RenderTimings& GetTimings() const { return Timings; }

  // has the graphics card's time measured from here on, for GetGpuTimings
  void SetGpuTiming(bool On);
  // the newest frame the card has finished with. main thread only
  std::optional<GpuTimings> GetGpuTimings() const;

  float GetDeltaTime();

  std::vector<float> GetRenderWindowDimensions();

  ViewPortController* FindViewPortFromDevice(InputDevice* Device);
};
