// Copyright (c) 2025 Henry Frodsham
#include "render/RenderSystem.h"

#ifdef _WIN32
// only for showing the arrow cursor over a fullscreen window
#include <Windows.h>
#endif

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "core/PerfZones.h"
#include "render/BgfxDevice.h"
#include "render/BgfxMath.h"
#include "render/MeshAsset.h"
#include "render/WorldScene.h"

namespace {
// the camera's projection takes depth to -1 to 1, as OpenGL (and Ogre) do.
// Direct3D wants 0 to 1, so the depth row is halved and moved up by w
Mat4 ForBackendDepth(Mat4 Projection, bool HomogeneousDepth) {
  if (!HomogeneousDepth) {
    for (int Col = 0; Col < 4; ++Col) {
      Projection.M[2][Col] =
          0.5f * Projection.M[2][Col] + 0.5f * Projection.M[3][Col];
    }
  }
  return Projection;
}

// the viewport's relative space, 0 to 1 across and down from its top left,
// onto clip space
Mat4 UiProjection() {
  Mat4 P = Mat4::Identity();
  P.M[0][0] = 2.f;
  P.M[0][3] = -1.f;
  P.M[1][1] = -2.f;
  P.M[1][3] = 1.f;
  return P;
}

// a scene view and a UI view per viewport
constexpr bgfx::ViewId kViewsPerViewPort = 2;

std::pair<SDL_WindowID, bool*> CloseWatch;
}  // namespace

uint32_t BgfxDebugFlags(bool ShowFrameStats, bool TimeGpu) {
  uint32_t Flags = TimeGpu ? BGFX_DEBUG_PROFILER : BGFX_DEBUG_NONE;
#ifndef NDEBUG
  if (ShowFrameStats) Flags |= BGFX_DEBUG_STATS;
#endif
  return Flags;
}

std::optional<GpuTimings> ReadGpuTimings(const bgfx::Stats& Stats) {
  if (Stats.gpuTimerFreq <= 0) return std::nullopt;
  const auto Ms = [&Stats](int64_t Begin, int64_t End) {
    return 1000.0 * static_cast<double>(std::max<int64_t>(End - Begin, 0)) /
           static_cast<double>(Stats.gpuTimerFreq);
  };
  GpuTimings Times;
  Times.Frame = Stats.gpuFrameNum;
  // the views alone: Stats' own gpuTimeBegin to gpuTimeEnd takes in the card
  // idling until the next frame, so it follows the frame rate, not the work
  for (uint16_t Index = 0; Index < Stats.numViews; ++Index) {
    const bgfx::ViewStats& View = Stats.viewStats[Index];
    // a viewport's scene view is its first, and its UI's the second
    double* Into =
        View.view % kViewsPerViewPort == 0 ? &Times.SceneMs : &Times.UiMs;
    *Into += Ms(View.gpuTimeBegin, View.gpuTimeEnd);
  }
  if (Times.TotalMs() <= 0) return std::nullopt;
  return Times;
}

bool SDLCALL WatchForClose(void* User, SDL_Event* Event) {
  if (Event->type == SDL_EVENT_WINDOW_CLOSE_REQUESTED) {
    auto* Closed = static_cast<std::pair<SDL_WindowID, bool*>*>(User);
    if (Event->window.windowID == Closed->first) {
      *Closed->second = true;
    }
  }
  return true;
}

RenderSystem::RenderSystem()
    : DefaultViewPort(nullptr), SDLWindow(nullptr), RenderErrorReporter() {
  RenderBus = std::make_unique<EventBus>();
  // only publishes to render bus so why bother specifying the bus each time
  RenderQueue = std::make_unique<EventQueue>(RenderBus.get());

  DeltaTime = 1.f;

  LastFrameTime = std::chrono::steady_clock::now();

  RenderConfig =
      std::make_unique<ConfigManager>("VideoSettings", &RenderErrorReporter);
  Scene = std::make_unique<WorldScene>(this);
}
RenderSystem::~RenderSystem() { Shutdown(); }

void RenderSystem::Shutdown() {
  if (HasShutDown) {
    return;
  }
  HasShutDown = true;
  // waits for a globe still being built, and frees what it has on the GPU
  Scene->ReleaseGpu();
  // the overlays hold RmlUi elements, so they go before RmlUi does
  OverlayControl.reset();
  // RmlUi releases its geometry and textures here, so before bgfx goes
  if (RmlStarted) {
    Rml::Shutdown();
    UiContexts.clear();
    SharedUiContext = nullptr;
    RmlRenderer.Destroy();
    RmlStarted = false;
  }
  ViewPorts.clear();
  if (Gpu) {
    for (auto& [Name, Mesh] : Meshes) {
      if (bgfx::isValid(Mesh.Vertices)) bgfx::destroy(Mesh.Vertices);
      if (bgfx::isValid(Mesh.Indices)) bgfx::destroy(Mesh.Indices);
    }
    if (bgfx::isValid(RmlSampler)) bgfx::destroy(RmlSampler);
    Shaders.Destroy();
    BgfxDevice::Release();
    Gpu = false;
  }
  if (SDLWindow) {
    SDL_RemoveEventWatch(WatchForClose, &CloseWatch);
    SDL_DestroyWindow(SDLWindow);
    SDLWindow = nullptr;
  }
  SDL_Quit();
}
// main render loop, run regardless of state to maintain responsiveness
void RenderSystem::RenderFrame(float TickAlpha) {
  auto FrameStart = std::chrono::steady_clock::now();
  Timings = RenderTimings();

  DeltaTime = std::chrono::duration<float>(FrameStart - LastFrameTime).count();

  LastFrameTime = FrameStart;

  if (SDLWindow && !WindowClosed) {
    {
      PERF_ZONE("render/Queue");
      ScopedAddMs Timer(&Timings.QueueMs);
      if (OverlayControl) OverlayControl->BeginBatch();
      RenderQueue->Dispatch();
      if (OverlayControl) OverlayControl->EndBatch();
    }
    if (OverlayControl) {
      OverlayControl->AdvanceCaret(DeltaTime);
      // text input can bring up an on screen keyboard or an IME, so it is on
      // only while there is somewhere for the text to go
      const bool Typing = OverlayControl->IsTyping();
      if (Typing != TextInputOn) {
        TextInputOn = Typing;
        if (Typing) {
          SDL_StartTextInput(SDLWindow);
        } else {
          SDL_StopTextInput(SDLWindow);
        }
      }
    }
    Scene->Update(TickAlpha);

    if (Gpu) {
      int Width = 0, Height = 0;
      SDL_GetWindowSizeInPixels(SDLWindow, &Width, &Height);
      if (Width != BackbufferWidth || Height != BackbufferHeight) {
        ResizeTo(Width, Height);
      }
      {
        PERF_ZONE("render/Upload");
        UploadMeshes();
        Scene->Upload();
      }
      const size_t MaxViews = bgfx::getCaps()->limits.maxViews;
      {
        PERF_ZONE("render/DrawViewPorts");
        for (size_t Index = 0; Index < ViewPorts.size(); ++Index) {
          const size_t SceneView = Index * kViewsPerViewPort;
          if (SceneView + 1 >= MaxViews) {
            break;
          }
          DrawViewPort(ViewPorts[Index].get(),
                       static_cast<bgfx::ViewId>(SceneView),
                       static_cast<bgfx::ViewId>(SceneView + 1));
        }
      }
      {
        PERF_ZONE("render/bgfxFrame");
        bgfx::frame();
      }
    }
    {
      PERF_ZONE("render/CameraSnapshots");
      Scene->OnFrameDrawn();
    }
    Timings.TotalMs = std::chrono::duration<double, std::milli>(
                          std::chrono::steady_clock::now() - FrameStart)
                          .count();
  } else {
    // window closed, shutdown app. Ogre took the window away when its close
    // button was pressed, so it goes from the screen here too
    if (SDLWindow) {
      SDL_HideWindow(SDLWindow);
    }
    RenderErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::RENDER_WINDOW_CLOSED));
  }
}

void RenderSystem::ResizeTo(int Width, int Height) {
  BackbufferWidth = Width;
  BackbufferHeight = Height;
  bgfx::reset(static_cast<uint32_t>(std::max(Width, 1)),
              static_cast<uint32_t>(std::max(Height, 1)), BGFX_RESET_NONE);
  for (const auto& Controller : ViewPorts) {
    Controller->SetWindowSize(Width, Height);
  }
}

void RenderSystem::UploadMeshes() {
  for (auto& [Name, Mesh] : Meshes) {
    if (bgfx::isValid(Mesh.Vertices) || Mesh.Data.Vertices.empty()) {
      continue;
    }
    Mesh.Vertices = bgfx::createVertexBuffer(
        bgfx::copy(Mesh.Data.Vertices.data(),
                   static_cast<uint32_t>(Mesh.Data.Vertices.size() *
                                         sizeof(float))),
        MeshLayout);
    Mesh.Indices = bgfx::createIndexBuffer(
        bgfx::copy(Mesh.Data.Indices.data(),
                   static_cast<uint32_t>(Mesh.Data.Indices.size() *
                                         sizeof(uint32_t))),
        BGFX_BUFFER_INDEX32);
    Mesh.Data = MeshData();
  }
}

// the scene, then the UI over it
void RenderSystem::DrawViewPort(ViewPortController* Controller,
                                bgfx::ViewId SceneView, bgfx::ViewId UiView) {
  const PixelRect Rect = Controller->GetPixelRect();
  const uint16_t X = static_cast<uint16_t>(std::max(Rect.Left, 0));
  const uint16_t Y = static_cast<uint16_t>(std::max(Rect.Top, 0));
  const uint16_t W = static_cast<uint16_t>(std::max(Rect.Width, 0));
  const uint16_t H = static_cast<uint16_t>(std::max(Rect.Height, 0));

  bgfx::setViewRect(SceneView, X, Y, W, H);
  // black, as an Ogre viewport's background was
  bgfx::setViewClear(SceneView, BGFX_CLEAR_COLOR | BGFX_CLEAR_DEPTH,
                     0x000000ff, 1.f, 0);
  bgfx::setViewMode(SceneView, bgfx::ViewMode::Sequential);

  const OrbitCamera& Camera = Controller->GetCamera();
  float View[16], Projection[16];
  ToBgfx(Camera.View(), View);
  ToBgfx(ForBackendDepth(Camera.Projection(Controller->Aspect()),
                         bgfx::getCaps()->homogeneousDepth),
         Projection);
  bgfx::setViewTransform(SceneView, View, Projection);
  bgfx::touch(SceneView);

  Scene->Draw(*Controller, SceneView);
  // whatever a scene leaves set would be the UI's first draw's too
  bgfx::discard();

  bgfx::setViewRect(UiView, X, Y, W, H);
  bgfx::setViewMode(UiView, bgfx::ViewMode::Sequential);
  float UiTransform[16];
  ToBgfx(UiProjection(), UiTransform);
  bgfx::setViewTransform(UiView, nullptr, UiTransform);
  // what is drawn over every viewport, then the viewport's own
  DrawUiContext(SharedUiContext, Controller, UiView);
  DrawUiContext(GetUiContext(Controller), Controller, UiView);
}

void RenderSystem::DrawUiContext(Rml::Context* Context,
                                 ViewPortController* Controller,
                                 bgfx::ViewId UiView) {
  if (Context == nullptr) return;
  const PixelRect Rect = Controller->GetPixelRect();
  // a viewport's own context is laid out at its size. the shared one is laid
  // out at the first viewport's and drawn over each in the same proportions,
  // as an overlay drawn over every viewport always was
  if (Context != SharedUiContext || Controller == ViewPorts.front().get()) {
    const Rml::Vector2i Size(std::max(Rect.Width, 1), std::max(Rect.Height, 1));
    // a context is made at the window's size, and a viewport changes size
    // when the window does or the screen is split, so captions fitted at the
    // old size are measured again before anything is drawn at the new one
    if (Context->GetDimensions() != Size) {
      Context->SetDimensions(Size);
      if (OverlayControl) OverlayControl->RefitContext(Context);
    }
    ScopedAddMs Timer(&Timings.UiUpdateMs);
    Context->Update();
  }
  const Rml::Vector2i Layout = Context->GetDimensions();
  RmlRenderer.BeginContext(UiView, Rect.Left, Rect.Top, Rect.Width,
                           Rect.Height, Layout.x, Layout.y);
  {
    ScopedAddMs Timer(&Timings.UiRenderMs);
    Context->Render();
    RmlRenderer.EndContext();
  }
  Timings.UiDraws += RmlRenderer.DrawsThisContext();
}

Rml::Context* RenderSystem::GetUiContext(ViewPortController* Viewport) const {
  auto Found = UiContexts.find(Viewport);
  return Found == UiContexts.end() ? nullptr : Found->second;
}

bool RenderSystem::InitRmlUi() {
  Rml::SetSystemInterface(&RmlSystem);
  Rml::SetRenderInterface(&RmlRenderer);
  if (!Rml::Initialise()) {
    RenderErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::UI_LIBRARY_MESSAGE, "RmlUi would not start"));
    return false;
  }
  // the UI's font, then the fallback for any glyph or family it lacks
  for (const auto& [Path, Fallback] : {std::pair{UiFontPath(), false},
                                       std::pair{UiFallbackFontPath(), true}}) {
    if (!Rml::LoadFontFace(Path.string(), Fallback)) {
      RenderErrorReporter.Report(ErrorDetail::CreateError(
          ErrorCode::UI_LIBRARY_MESSAGE, "no UI font at " + Path.string()));
    }
  }
  SharedUiContext = Rml::CreateContext(
      "shared", Rml::Vector2i(std::max(BackbufferWidth, 1),
                              std::max(BackbufferHeight, 1)));
  return true;
}

// makes the window and starts bgfx on it
void RenderSystem::Init() {
  if (IsInit) {
    return;
  }
  // SDL3 makes the process per monitor (v2) DPI aware itself when the video
  // subsystem starts, which SDL2 needed SDL_HINT_WINDOWS_DPI_AWARENESS for.
  // the gamepad subsystem brings the joystick one with it, and the mapping
  // database that names each pad's controls
  if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD)) {
    // sdl failed init, throw fatal
    RenderErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::SDL_FAILED_INIT));
  }

  RenderWindowSettings.Name =
      RenderConfig->GetValueOrDefault<std::string>("WindowName");
  RenderWindowSettings.Width =
      RenderConfig->GetValueOrDefault<unsigned int>("WindowWidth");
  RenderWindowSettings.Height =
      RenderConfig->GetValueOrDefault<unsigned int>("WindowHeight");
  RenderWindowSettings.FullScreen =
      RenderConfig->GetValueOrDefault<bool>("FullScreen");

  // the size asked for is the drawable area, in pixels, as the window Ogre
  // made was. the process is DPI aware, so SDL doesn't scale it
  SDL_WindowFlags Flags = SDL_WINDOW_RESIZABLE;
  if (HiddenWindow) {
    // never shown, so it never takes focus from what the user has open
    Flags |= SDL_WINDOW_HIDDEN;
  } else if (RenderWindowSettings.FullScreen) {
    Flags |= SDL_WINDOW_FULLSCREEN;
  }
  SDLWindow = SDL_CreateWindow(RenderWindowSettings.Name.c_str(),
                               static_cast<int>(RenderWindowSettings.Width),
                               static_cast<int>(RenderWindowSettings.Height),
                               Flags);
  if (!SDLWindow) {
    RenderErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::SDL_FAILED_WINDOW,
        fmt::format("SDL reported: {}", SDL_GetError())));
  }
  if (RenderWindowSettings.FullScreen) {
#ifdef _WIN32
    while (::ShowCursor(TRUE) < 0);  // NOLINT [whitespace/empty_loop_body]
    ::SetCursor(
        ::LoadCursor(NULL, IDC_ARROW));  // NOLINT [whitespace/end_of_line]
#endif
  }
  if (SDLWindow) {
    SDL_SetWindowRelativeMouseMode(SDLWindow, false);
    SDL_SetWindowMouseGrab(SDLWindow, false);
    CloseWatch = {SDL_GetWindowID(SDLWindow), &WindowClosed};
    SDL_AddEventWatch(WatchForClose, &CloseWatch);
    SDL_GetWindowSizeInPixels(SDLWindow, &BackbufferWidth, &BackbufferHeight);
    Gpu = InitGpu();
  }

  RmlStarted = InitRmlUi();
  OverlayControl = std::make_unique<OverlayController>(
      [this](ViewPortController* Viewport) {
        return Viewport != nullptr ? GetUiContext(Viewport) : SharedUiContext;
      });

  DefaultViewPort = CreateViewPort();

  InitRenderResponsibility();
  IsInit = true;
}

bool RenderSystem::InitGpu() {
  bgfx::Init Start;
  Start.type = ShaderLibrary::NativeBackend();
  if (Setup.ScratchBytes > 0) {
    Start.limits.transientVbSize = Setup.ScratchBytes;
  }
  Start.callback = &ShotSink;
  const SDL_PropertiesID Window = SDL_GetWindowProperties(SDLWindow);
#if defined(_WIN32)
  Start.platformData.nwh = SDL_GetPointerProperty(
      Window, SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr);
#elif defined(__linux__)
  // whichever of X11 and Wayland SDL opened the window with
  const char* Driver = SDL_GetCurrentVideoDriver();
  if (Driver != nullptr && SDL_strcmp(Driver, "wayland") == 0) {
    Start.platformData.type = bgfx::NativeWindowHandleType::Wayland;
    Start.platformData.ndt = SDL_GetPointerProperty(
        Window, SDL_PROP_WINDOW_WAYLAND_DISPLAY_POINTER, nullptr);
    Start.platformData.nwh = SDL_GetPointerProperty(
        Window, SDL_PROP_WINDOW_WAYLAND_SURFACE_POINTER, nullptr);
  } else {
    Start.platformData.ndt = SDL_GetPointerProperty(
        Window, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, nullptr);
    Start.platformData.nwh = reinterpret_cast<void*>(static_cast<uintptr_t>(
        SDL_GetNumberProperty(Window, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0)));
  }
#endif
  Start.resolution.width = static_cast<uint32_t>(std::max(BackbufferWidth, 1));
  Start.resolution.height =
      static_cast<uint32_t>(std::max(BackbufferHeight, 1));
  // no vsync, as Ogre's window had none
  Start.resolution.reset = BGFX_RESET_NONE;
  if (!BgfxDevice::Acquire(Start)) {
    RenderErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::RENDERER_FAILED_INIT));
    return false;
  }

  ApplyDebugFlags();

  std::string Why;
  if (!Shaders.Load(bgfx::getRendererType(), &Why)) {
    RenderErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::RENDERER_FAILED_INIT, Why));
  }
  RmlSampler = bgfx::createUniform("s_texture", bgfx::UniformType::Sampler);
  RmlRenderer.UseProgram(Shaders.Get(RmlProgram), RmlSampler);

  // as MeshData lays a vertex out
  MeshLayout.begin()
      .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
      .add(bgfx::Attrib::Normal, 3, bgfx::AttribType::Float)
      .add(bgfx::Attrib::TexCoord0, 2, bgfx::AttribType::Float)
      .end();
  Scene->OnGpuReady();
  return true;
}

// add a new camera to the game world, usually indicates a new split screen
// instance but isnt exclusive
std::vector<ViewPortController*> RenderSystem::ViewPortList() const {
  std::vector<ViewPortController*> List;
  for (const auto& ViewPort : ViewPorts) {
    List.push_back(ViewPort.get());
  }
  return List;
}

ViewPortController* RenderSystem::CreateViewPort() {
  ViewPortController* newController =
      ViewPorts
          .emplace_back(std::make_unique<ViewPortController>(BackbufferWidth,
                                                             BackbufferHeight))
          .get();

  Scene->OnViewPortCreated(newController);

  if (RmlStarted) {
    UiContexts[newController] = Rml::CreateContext(
        "viewport_" + std::to_string(ViewPorts.size()),
        Rml::Vector2i(std::max(BackbufferWidth, 1),
                      std::max(BackbufferHeight, 1)));
  }

  ScaleViewPorts();

  return newController;
}

void RenderSystem::ScaleViewPorts() {
  int NumberToScale = ViewPorts.size();
  for (int I = 0; I < NumberToScale; I++) {
    ViewPortController* VPC = ViewPorts.at(I).get();

    // the amount of relative screen size per viewport to add
    // each viewPort gets an equal portion
    float SizePerVP =
        1.f / float(NumberToScale);  // NOLINT [readability/casting]

    VPC->ChangeViewPortDimensions(SizePerVP * static_cast<float>(I), 0.f,
                                  SizePerVP, 1.f);
  }
}

// delegates render responsibility to other classes
// think of e.g OverlayController as an arm and RenderSystem as the body
void RenderSystem::InitRenderResponsibility() {
  OverlayController* Overlays = OverlayControl.get();
  // overlay controller
  RenderBus->Subscribe<OverlayAddBoxEvent>(std::bind(
      &OverlayController::AddBox, Overlays, std::placeholders::_1));
  RenderBus->Subscribe<OverlayAddTextEvent>(std::bind(
      &OverlayController::AddText, Overlays, std::placeholders::_1));
  RenderBus->Subscribe<OverlayEditPanelEvent>(std::bind(
      &OverlayController::EditPanel, Overlays, std::placeholders::_1));
  RenderBus->Subscribe<OverlayFitPanelToTextEvent>(
      std::bind(&OverlayController::FitPanelToText, Overlays,
                std::placeholders::_1));
  RenderBus->Subscribe<OverlayGroupEvent>(std::bind(
      &OverlayController::GroupElements, Overlays, std::placeholders::_1));
  RenderBus->Subscribe<OverlayWindowEvent>(std::bind(
      &OverlayController::AddWindow, Overlays, std::placeholders::_1));
  RenderBus->Subscribe<OverlayAddPieEvent>(std::bind(
      &OverlayController::AddPie, Overlays, std::placeholders::_1));
  RenderBus->Subscribe<OverlaySetPieEvent>(std::bind(
      &OverlayController::SetPie, Overlays, std::placeholders::_1));
  RenderBus->Subscribe<OverlayPiePressEvent>(std::bind(
      &OverlayController::SetPiePress, Overlays, std::placeholders::_1));
  RenderBus->Subscribe<OverlayAddLineEvent>(std::bind(
      &OverlayController::AddLine, Overlays, std::placeholders::_1));
  RenderBus->Subscribe<OverlaySetLineEvent>(std::bind(
      &OverlayController::SetLine, Overlays, std::placeholders::_1));
  RenderBus->Subscribe<OverlayAddTextEntryEvent>(std::bind(
      &OverlayController::AddTextEntry, Overlays, std::placeholders::_1));
  RenderBus->Subscribe<FocusTextEntryEvent>(std::bind(
      &OverlayController::FocusTextEntry, Overlays, std::placeholders::_1));
  RenderBus->Subscribe<TypedTextCommand>(std::bind(
      &OverlayController::TypeText, Overlays, std::placeholders::_1));
  RenderBus->Subscribe<OverlayEditTextEvent>(std::bind(
      &OverlayController::EditText, Overlays, std::placeholders::_1));
  RenderBus->Subscribe<CreateOverlayEvent>(
      std::bind(&OverlayController::CreateOverlay, Overlays,
                std::placeholders::_1));
  RenderBus->Subscribe<ChangeOverlayVisibilityEvent>(
      std::bind(&OverlayController::ChangeOverlayVisibility, Overlays,
                std::placeholders::_1));
  RenderBus->Subscribe<CursorMovementEvent>(
      std::bind(&OverlayController::OverlayCursorCheck, Overlays,
                std::placeholders::_1));
  RenderBus->Subscribe<PressActionCommand>(
      std::bind(&OverlayController::OverlayPressedCheck, Overlays,
                std::placeholders::_1));
  RenderBus->Subscribe<RegisterOnPressCallBackEvent>(
      std::bind(&OverlayController::RegisterOnPressCallBack, Overlays,
                std::placeholders::_1));
  RenderBus->Subscribe<OverlayAddTextToPanelEvent>(
      std::bind(&OverlayController::AddTextToPanel, Overlays,
                std::placeholders::_1));
  RenderBus->Subscribe<OverlayAddBoxToPanelEvent>(
      std::bind(&OverlayController::AddBoxToPanel, Overlays,
                std::placeholders::_1));

  // the cameras
  RenderBus->Subscribe<ChangeCameraOrbitAngleEvent>(
      std::bind(&RenderSystem::ChangeCameraOrbit, this, std::placeholders::_1));
  RenderBus->Subscribe<ChangeCameraOrbitDepthEvent>(
      std::bind(&RenderSystem::ChangeCameraDepth, this, std::placeholders::_1));
  // config reloads. the render side is only safe to touch from the thread
  // that drains this queue, so an options page announces on the application
  // bus and the announcement is forwarded here rather than acted on where it
  // was made
  RenderBus->Subscribe<ConfigAppliedEvent>(std::bind(
      &RenderSystem::ReloadConfiguration, this, std::placeholders::_1));

  Scene->Listen(RenderBus.get());
}

// VideoSettings has been rewritten, and is only reread. the window is built
// once, at startup, and every viewport, overlay and input translator in the
// application is laid out against the size it was built at - resizing it from
// under all of them mid session moves things nobody asked to move, so the new
// size is what the next launch starts with. the frame stats overlay moves
// nothing, so it is turned on or off straight away
void RenderSystem::ReloadConfiguration(ConfigAppliedEvent Event) {
  if (Event.ConfigName != "VideoSettings") {
    return;
  }

  RenderConfig->LoadOrReload();
  if (Gpu) ApplyDebugFlags();
}

void RenderSystem::ApplyDebugFlags() {
  bgfx::setDebug(BgfxDebugFlags(
      RenderConfig->GetValueOrDefault<bool>("DebugFrameStats"), TimeGpu));
}

void RenderSystem::SetGpuTiming(bool On) {
  TimeGpu = On;
  if (Gpu) ApplyDebugFlags();
}

std::optional<GpuTimings> RenderSystem::GetGpuTimings() const {
  if (!Gpu || !TimeGpu) return std::nullopt;
  return ReadGpuTimings(*bgfx::getStats());
}

float RenderSystem::GetDeltaTime() { return DeltaTime; }
SDL_Window* RenderSystem::GetSDLWindow() { return SDLWindow; }

WindowDescription RenderSystem::GetPrimaryWindowInformation() {
  return RenderWindowSettings;
}

ViewPortController* RenderSystem::GetPrimaryViewport() {
  return DefaultViewPort;
}

bool RenderSystem::EnsureMeshLoaded(const std::string& MeshName) {
  if (Meshes.contains(MeshName)) {
    return true;
  }

  LoadedMesh Mesh;
  std::string Why;
  if (!LoadGltfMesh(MeshAssetPath(Setup.MeshFolder, MeshName), &Mesh.Data,
                    &Why)) {
    RenderErrorReporter.Report(
        ErrorDetail::CreateError(ErrorCode::MESH_LOAD_FAILED, Why));
    return false;
  }
  // the box the .mesh files had, so the health bar's anchor (the mesh's
  // height) is where it was
  Mesh.BoundsMin = Mesh.Data.BoundsMin;
  Mesh.BoundsMax = Mesh.Data.BoundsMax;
  if (Mesh.Data.HasColour) {
    Mesh.Tint = Rgba{Mesh.Data.Colour[0], Mesh.Data.Colour[1],
                     Mesh.Data.Colour[2], Mesh.Data.Colour[3]};
  }
  Meshes.emplace(MeshName, std::move(Mesh));
  return true;
}

const LoadedMesh* RenderSystem::FindMesh(const std::string& MeshName) const {
  auto Found = Meshes.find(MeshName);
  return Found == Meshes.end() ? nullptr : &Found->second;
}

ViewPortController* RenderSystem::FindViewPortFromDevice(InputDevice* Device) {
  for (const auto& VPC : ViewPorts) {
    if (VPC->IsControllerByDevice(Device)) {
      return VPC.get();
    }
  }
  return nullptr;
}

std::vector<float> RenderSystem::GetRenderWindowDimensions() {
  int Width = 0, Height = 0;
  if (SDLWindow) {
    SDL_GetWindowSizeInPixels(SDLWindow, &Width, &Height);
  }
  return std::vector<float>{static_cast<float>(Width),
                            static_cast<float>(Height)};
}

void RenderSystem::ChangeCameraOrbit(ChangeCameraOrbitAngleEvent Event) {
  Event.ViewportToControl->MoveCameraOrbitingPoint2DMotion(
      Event.RelativeMotion, Event.ViewportToControl->GetOrbitPoint());
}
void RenderSystem::ChangeCameraDepth(ChangeCameraOrbitDepthEvent Event) {
  Event.ViewportToControl->MoveCameraDepth(
      Event.WheelDelta, Event.ViewportToControl->GetOrbitPoint());
}
// singleton access, so there is one window and one bgfx
RenderSystem& RenderSystem::GetInstance() {
  static RenderSystem Instance;
  return Instance;
}
