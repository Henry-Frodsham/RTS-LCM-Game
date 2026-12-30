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

#include <entt/container/dense_set.hpp>

#include "core/CameraSnapshot.h"
#include "render/BgfxInclude.h"
#include "core/ConfigEvent.h"
#include "core/ConfigManager.h"
#include "core/ErrorReporter.h"
#include "core/EventBus.h"
#include "core/EventQueue.h"
#include "render/CameraEvent.h"
#include "render/GlobeEvent.h"
#include "render/GlobeInterface.h"
#include "render/MeshAsset.h"
#include "render/OrbitCamera.h"
#include "render/RenderColours.h"
#include "ui/OverlayController.h"
#include "ui/OverlayEvent.h"
#include "render/RenderTimings.h"
#include "render/RmlUiBackend.h"
#include "render/RenderEvent.h"
#include "render/ScreenShot.h"
#include "render/ShaderLibrary.h"
#include "sim/SimulationLinks.h"
#include "render/TickInterpolation.h"
#include "render/UnitIndicatorController.h"
#include "render/ViewFrustum.h"
#include "render/ViewPortController.h"
#include "sim/WorldEvent.h"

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

// a unit's facing arrow: a solid in its own space, pointing along +z with
// +y up, carried at Offset from the unit (in the unit's space, so it turns
// and scales with it) but turned only by its own Orientation
struct FacingArrowObject {
  // three to a triangle, in the arrow's own space
  std::vector<Vec3> Triangles;
  Vec3 Offset;
  Quat Orientation;
  float OwnerId = 0.f;
  bool Visible = false;
};

// a city's zone, as UpdateCityZoneEvent last gave it: the ribbon round it,
// a triangle strip drawn while the city is selected, and its houses, each
// drawn in HouseMesh where its transform puts it
struct CityZoneObject {
  std::vector<Vec3> Ribbon;
  std::vector<Mat4> Houses;
  std::string HouseMesh;
};

// everything the render side holds for one unit, drawn every frame from here
struct UnitRenderObjects {
  // the labels the unit and its mesh were made with, for debugging
  std::string NodeName;
  std::string MeshLabel;
  // the mesh it draws (see RenderSystem::EnsureMeshLoaded), or empty while
  // it has none
  std::string MeshName;
  // the top of the mesh's box, in the mesh's own space
  float MeshTop = 0.f;

  // where it is drawn this frame, turned and scaled as the unit's scene node
  // was: scaled, then turned, then moved
  Vec3 Position;
  Quat Orientation;
  // the way it last turned (SyncUnitMotionEvent), kept as it is turned
  // to the surface. unused until HasHeading
  Vec3 Heading;
  bool HasHeading = false;
  float Scale = 1.f;

  // a unit waiting inside a settlement is neither drawn nor bannered
  bool Hidden = false;

  // WHITE, or RED_UNIT while selected (SceneColours::OwnedUnitColour), and
  // the player who owns it, which vs_unit compares with the viewing player
  std::string Material = "WHITE";
  float OwnerId = 0.f;

  bool HasArrow = false;
  FacingArrowObject Arrow;

  // a city's ground, if it is one
  CityZoneObject Zone;

  // where the simulation had the unit at the end of the last two ticks. the
  // unit is placed between them every frame (PlaceUnitsBetweenTicks)
  TickPositions Motion;

  bool HasMesh() const { return !MeshName.empty(); }
  // turned to stand on the surface, facing its Heading if it has one
  void StandOn(const Vec3& Normal);
  Mat4 Transform() const;
  // the facing arrow's: at its offset from the unit, turned its own way
  Mat4 ArrowTransform() const;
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

// one unit in an instanced draw, as vs_unit reads it: its model matrix
// column by column (i_data0 to i_data3), then its owned colour and its owner
// (i_data4). a multiple of 16 bytes, as bgfx's instance data has to be
struct UnitInstance {
  float Model[16];
  float ColourAndOwner[4];
};
static_assert(sizeof(UnitInstance) % 16 == 0);

// the units one view draws, by mesh name: one instanced draw per mesh
using UnitInstanceBatches =
    std::unordered_map<std::string, std::vector<UnitInstance>>;

// where a house whose mesh is MeshHeight tall is drawn: tilted with the ground
// and sunk a little into it, so a box on a slope has no gap under its
// downhill edge
Mat4 HouseTransform(const GroundPoint& House, float MeshHeight);

// every unit in Units with a mesh in Meshes whose bounding sphere is in
// Frustum, by mesh, and every city's houses in the same way. houses are
// everyone's: their owner is -1, which vs_unit shows every viewer alike.
// Out's lists are emptied first but keep their memory, so a frame reuses the
// last one's. run per view by RenderSystem::DrawViewPort
void CollectUnitInstances(
    const std::unordered_map<entt::entity, UnitRenderObjects>& Units,
    const std::unordered_map<std::string, LoadedMesh>& Meshes,
    const ViewFrustum& Frustum, UnitInstanceBatches* Out);

// every visible facing arrow in Units, moved into world space and gathered by
// owner, so each owner's arrows are one draw rather than one each. the arrows
// all share one shape, so the vertices are moved here rather than drawn
// instanced. Out's lists are emptied first but keep their memory
using FacingArrowBatches = std::map<float, std::vector<Vec3>>;
void CollectFacingArrows(
    const std::unordered_map<entt::entity, UnitRenderObjects>& Units,
    FacingArrowBatches* Out);

// Banners moved to where their units are drawn this frame, leaving out any
// whose unit the render side has no objects for. a banner stands on its own
// Lift, so a unit drawn with no mesh of its own, a city drawn as its zone,
// keeps its banner. a click is tested against where the tick left the unit
// (ECSHelper::BannerUnder), a sliver away at most
std::vector<UnitBanner> PinBanners(
    std::vector<UnitBanner> Banners,
    const std::unordered_map<entt::entity, UnitRenderObjects>& Units);

// a player's hold-to-preview path line: a ribbon along the path, as a
// triangle strip
struct PathPreviewObject {
  std::vector<Vec3> Strip;
  bool Visible = false;
};

// the settlement a player is placing (UpdateSettlementPreviewEvent): the
// ground of its zone as triangles, and its houses, each drawn in HouseMesh
// where its transform puts it. Caption goes on a banner over Middle, above
// the zone's Edge
struct SettlementPreviewObject {
  std::vector<Vec3> Ground;
  std::vector<Mat4> Houses;
  std::string HouseMesh;
  bool Valid = false;
  GroundPoint Middle;
  std::vector<Vec3> Edge;
  std::string Caption;
};

// the banner over the settlement Owner is placing, which only they see
UnitBanner PreviewBanner(int Owner, const SettlementPreviewObject& Preview);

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
// window gets the globe, the units, their facing arrows and the path previews
// through its own camera, then the overlay model drawn over it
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

  std::unique_ptr<UnitIndicatorController> IndicatorControl;

  ErrorReporter RenderErrorReporter;

  ViewPortController* DefaultViewPort;

  std::unique_ptr<GlobeInterface> GlobeInt;

  // each player's hold-to-preview path line, by player id, made on first
  // use. one each so that two players previewing at once don't redraw one
  // line between them, and one player's hide leaves the others' alone. each
  // is drawn on its own player's viewport only, as a unit's selection colour
  // is (see AddOwnerShipToEnt)
  std::unordered_map<int, PathPreviewObject> PathPreviews;
  // the settlement each player is placing, by player id. none for a player who
  // isn't
  std::unordered_map<int, SettlementPreviewObject> SettlementPreviews;
  // the roads each player has laid, as the triangles of their ribbons in
  // chunks that each fit one draw, drawn on that player's viewport only
  // (RoadsLaidEvent)
  std::map<int, std::vector<std::vector<Vec3>>> Roads;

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
  // the globe's vertex colours, and lens
  const ShaderProgramId GlobeProgram = Shaders.Add({"vs_globe", "fs_colour"});
  // units and cities, instanced
  const ShaderProgramId UnitProgram = Shaders.Add({"vs_unit", "fs_colour"});
  // facing arrows, zones, roads and previews
  const ShaderProgramId OwnerOnlyProgram =
      Shaders.Add({"vs_position", "fs_owner_only"});
  bgfx::UniformHandle OwnerUniform = BGFX_INVALID_HANDLE;
  bgfx::UniformHandle LensUniform = BGFX_INVALID_HANDLE;
  bgfx::UniformHandle ColourUniform = BGFX_INVALID_HANDLE;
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
  bgfx::VertexLayout GlobeColourLayout;
  bgfx::VertexLayout GlobeRichnessLayout;
  bgfx::VertexLayout PositionLayout;
  UnitInstanceBatches InstanceScratch;
  // this frame's facing arrows, gathered once and drawn in every view
  FacingArrowBatches ArrowScratch;
  // the globe's positions, its biomes' colours and its richness in every
  // deposit (GlobeLens.h), none of which change once it is made
  bgfx::VertexBufferHandle GlobeVertices = BGFX_INVALID_HANDLE;
  bgfx::VertexBufferHandle GlobeColours = BGFX_INVALID_HANDLE;
  std::vector<bgfx::VertexBufferHandle> GlobeRichness;
  void DestroyGlobeBuffers();
  std::vector<DepositSpec> GlobeDeposits;
  int32_t ActiveLens = -1;
  bgfx::IndexBufferHandle GlobeIndices = BGFX_INVALID_HANDLE;
  // the runs of GlobeIndices each viewport picks what to draw from
  GlobeChunks Chunks;

  // every mesh a unit has asked for, by name
  std::unordered_map<std::string, LoadedMesh> Meshes;

  // starts bgfx on the window and loads what it draws with. false, reported,
  // if it won't start
  bool InitGpu();
  // the window is a different size: the back buffer and every viewport
  // follow it
  void ResizeTo(int Width, int Height);
  // takes anything waiting (the globe, a new mesh) to the GPU
  void UploadWaiting();
  // one viewport's scene, then its overlays
  void DrawViewPort(ViewPortController* Controller, bgfx::ViewId SceneView,
                    bgfx::ViewId UiView);
  // one of the UI's RmlUi contexts, drawn over the viewport
  void DrawUiContext(Rml::Context* Context, ViewPortController* Controller,
                     bgfx::ViewId UiView);

  // each unit's render objects, by the unit's entity. the only place they are
  // held: events from the world side name the unit, never the objects. only
  // touched on the thread that drains RenderQueue
  std::unordered_map<entt::entity, UnitRenderObjects> UnitObjects;
  // the units still on their way between two ticks' positions. the rest are
  // drawn where they stand, and cost nothing to place each frame
  entt::dense_set<entt::entity> MovingUnits;
  // the bars or banners changed since they were last pinned
  bool PinsStale = false;

  // the inboxes SendGlobeTo has been given, sent the globe once it is built
  std::vector<EventQueue*> GlobeListeners;

  // the entry for Unit, or null if the render side holds nothing for it
  UnitRenderObjects* FindUnitObjects(entt::entity Unit);

  void InitRenderResponsibility();

  // re-pins every on screen unit indicator to where its unit now projects to.
  // has to run after the render queue is drained, not before it
  void UpdateUnitIndicators();

  void ScaleViewPorts();
  std::vector<ViewPortController*> ViewPortList() const;

  // give a viewport the clip planes and orbit distances that suit the globe.
  // a viewport made before there is a globe is set up against the size one
  // would be built at, and put right by ConfigureViewPortsForGlobe once the
  // real one exists
  void ConfigureViewPortForGlobe(ViewPortController* Controller);

  void ConfigureViewPortsForGlobe(GlobeGeneratedEvent Event);
  // switches the lens (SetLensEvent)
  void SetLens(SetLensEvent Event);

  void CreateSceneNodeFromEvent(CreateSceneNodeEvent Event);

  void CreateEntityFromEvent(CreateUnitMeshEvent Event);

  void SyncUnitMotion(const SyncUnitMotionEvent& Event);

  // every unit's positions move on a tick: see TickPositions
  void EndUnitTick(SimTickEndedEvent Event);

  void ScaleEntityFromEvent(ScaleEntityEvent Event);

  void RotateEntityToSurfaceNormal(RotateEntToSurfaceNormalEvent Event);

  void ChangeEntityMaterial(ChangeEntMaterialEvent Event);

  void ChangeUnitVisibility(ChangeUnitVisibilityEvent Event);

  void AddOwnerShipToEnt(AddOwnerShipToEntEvent Event);

  void CreateFacingArrow(CreateFacingArrowEvent Event);

  void UpdateFacingArrowOrientation(UpdateFacingArrowOrientationEvent Event);

  void ChangeFacingArrowVisibility(ChangeFacingArrowVisibilityEvent Event);

  void ChangeCameraOrbit(ChangeCameraOrbitAngleEvent Event);

  void ChangeCameraDepth(ChangeCameraOrbitDepthEvent Event);

  void DestroyUnitRenderObjects(DestroyUnitRenderObjectsEvent Event);

  // keeps the tick's health bar snapshot. the bars are pinned to their units
  // every frame, by PlaceUnitsBetweenTicks, since the units move between ticks
  void SyncUnitIndicators(SyncUnitIndicatorsEvent Event);

  // the last tick's health bar snapshot, as the simulation sent it
  std::vector<UnitIndicatorEntry> IndicatorSnapshot;

  // keeps the tick's banners, pinned with the bars
  void SyncUnitBanners(const SyncUnitBannersEvent& Event);

  // pins each health bar in IndicatorSnapshot to the top of its unit's mesh,
  // and each banner IndicatorControl holds to its unit, where the unit is drawn
  // this frame, and hands them to the indicator controller with the banners
  // of the settlements being placed
  void PinUnitIndicators();

  void UpdatePathPreview(UpdatePathPreviewEvent Event);
  void AddRoads(RoadsLaidEvent Event);
  void UpdateCityZone(UpdateCityZoneEvent Event);

  void UpdateSettlementPreview(UpdateSettlementPreviewEvent Event);

  // an options page rewrote VideoSettings or GlobeSettings - reread it, so a
  // later read is current. nothing here is applied to the window on the spot:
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

  // moves every unit's node TickAlpha of the way from where it stood the tick
  // before last to where it stood last tick, and its health bar with it. run
  // by RenderFrame after the render queue is drained. public for tests, which
  // never call RenderFrame
  void PlaceUnitsBetweenTicks(float TickAlpha);

  // sends every claimed viewport's camera, with the globe, to the inbox of
  // the instance that drives it (ViewPortController::SendCameraTo) as a
  // CameraFrameEvent. run by RenderFrame once the frame is drawn, so the
  // snapshots show the cameras as the players last saw them. public for
  // tests, which never call RenderFrame
  void PublishCameraSnapshots();

  // Inbox is sent a GlobeBuiltEvent when the globe is built, or straight
  // away if it already is. main thread only. this is how the simulation
  // is given its globe (ECSHelper::LinkInbox)
  void SendGlobeTo(EventQueue* Inbox);

  // run by GlobeInterface on this thread once it has published a globe
  void AnnounceGlobe(const Globe* Built);

  // the overlay controller, for tests to read its model and call its
  // handlers directly rather than through the render queue
  OverlayController* GetOverlayController() { return OverlayControl.get(); }

  // reads MeshName's glTF file (see MeshAsset.h) the first time it's asked
  // for. false, reported, if the file won't load
  bool EnsureMeshLoaded(const std::string& MeshName);

  // a mesh EnsureMeshLoaded has read, or null
  const LoadedMesh* FindMesh(const std::string& MeshName) const;

  // a player's path preview, or null before they first previewed one. for
  // tests
  const PathPreviewObject* GetPathPreview(int OwnerId) const;
  // the triangles of the roads OwnerId has laid, or null for none. for tests
  const std::vector<std::vector<Vec3>>* GetRoads(int OwnerId) const;
  // the settlement OwnerId is placing, or null
  const SettlementPreviewObject* GetSettlementPreview(int OwnerId) const;

  SDL_Window* GetSDLWindow();

  // whether the game window's close button has been pressed. the app stops
  // its loop and exits when it has, so the console goes with the window.
  // false before Init and when there never was a window: then there was no
  // close button to press
  bool IsWindowClosed() const { return WindowClosed; }

  WindowDescription GetPrimaryWindowInformation();

  // what the render side holds for Unit, or null. for tests and the render
  // thread only - like everything else here, not safe from another thread
  const UnitRenderObjects* GetUnitRenderObjects(entt::entity Unit) const;

  ViewPortController* GetPrimaryViewport();

  GlobeInterface* GetGlobeInterface() const { return GlobeInt.get(); }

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

  // what the simulation is handed to reach the render side: this system's
  // render queue, and the globe if one is built already. a later one is sent
  // to whatever SendGlobeTo was given
  SimulationLinks LinksForSimulation();

  float GetDeltaTime();

  std::vector<float> GetRenderWindowDimensions();

  ViewPortController* FindViewPortFromDevice(InputDevice* Device);
};
