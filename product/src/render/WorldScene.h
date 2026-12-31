// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include <entt/container/dense_set.hpp>

#include "engine/core/ConfigEvent.h"
#include "engine/core/ErrorReporter.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/render/BgfxInclude.h"
#include "engine/render/RenderSystem.h"
#include "engine/render/SceneLayer.h"
#include "engine/render/TickInterpolation.h"
#include "engine/render/ViewFrustum.h"
#include "engine/render/ViewPortController.h"
#include "render/GlobeEvent.h"
#include "render/GlobeInterface.h"
#include "render/RenderEvent.h"
#include "render/UnitIndicatorController.h"
#include "sim/SimulationLinks.h"
#include "sim/WorldEvent.h"

// where the game's meshes are, for MeshAssetPath
inline constexpr const char* kMeshFolder = "resources/globe/mesh";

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
// last one's. run per view by WorldScene::Draw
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

// this game's world as it is drawn: the globe and its lens, the units and
// their facing arrows, zones, roads, previews, bars and banners. it hears of
// them on the render bus. main thread only
class WorldScene : public SceneLayer {
 public:
  explicit WorldScene(RenderSystem* Renderer);

  void Listen(EventBus* RenderBus) override;
  void OnGpuReady() override;
  void OnViewPortCreated(ViewPortController* ViewPort) override;
  void Update(float TickAlpha) override;
  void Upload() override;
  // the globe, then every unit, then what is drawn over them: facing arrows
  // and path previews, which ignore depth and so have to come last. the view
  // draws in the order things are submitted
  void Draw(const ViewPortController& ViewPort,
            bgfx::ViewId SceneView) override;
  void OnFrameDrawn() override { PublishCameraSnapshots(); }
  // waits for a globe still being built
  void ReleaseGpu() override;

  // moves every unit's node TickAlpha of the way from where it stood the tick
  // before last to where it stood last tick, and its health bar with it. run
  // by Update. public for tests, which never call RenderFrame
  void PlaceUnitsBetweenTicks(float TickAlpha);

  // sends every claimed viewport's camera, with the globe, to the inbox of
  // the instance that drives it (ViewPortController::SendCameraTo) as a
  // CameraFrameEvent. run by OnFrameDrawn, so the snapshots show the cameras
  // as the players last saw them. public for tests, which never call
  // RenderFrame
  void PublishCameraSnapshots();

  // Inbox is sent a GlobeBuiltEvent when the globe is built, or straight
  // away if it already is. main thread only. this is how the simulation
  // is given its globe (ECSHelper::LinkInbox)
  void SendGlobeTo(EventQueue* Inbox);

  // run by GlobeInterface on this thread once it has published a globe
  void AnnounceGlobe(const Globe* Built);

  // what the render side holds for Unit, or null. for tests and the render
  // thread only - like everything else here, not safe from another thread
  const UnitRenderObjects* GetUnitRenderObjects(entt::entity Unit) const;
  // a player's path preview, or null before they first previewed one. for
  // tests
  const PathPreviewObject* GetPathPreview(int OwnerId) const;
  // the triangles of the roads OwnerId has laid, or null for none. for tests
  const std::vector<std::vector<Vec3>>* GetRoads(int OwnerId) const;
  // the settlement OwnerId is placing, or null
  const SettlementPreviewObject* GetSettlementPreview(int OwnerId) const;

  GlobeInterface* GetGlobeInterface() const { return GlobeInt.get(); }

  // what the simulation is handed to reach the render side: the render queue,
  // and the globe if one is built already. a later one is sent to whatever
  // SendGlobeTo was given
  SimulationLinks LinksForSimulation();

 private:
  RenderSystem* Renderer;
  ErrorReporter SceneErrorReporter;
  std::unique_ptr<GlobeInterface> GlobeInt;
  std::unique_ptr<UnitIndicatorController> IndicatorControl;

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

  // nothing is gathered for drawing until there is a GPU to draw it
  bool Gpu = false;
  // the globe's vertex colours, and lens
  ShaderProgramId GlobeProgram;
  // units and cities, instanced
  ShaderProgramId UnitProgram;
  // facing arrows, zones, roads and previews
  ShaderProgramId OwnerOnlyProgram;
  bgfx::UniformHandle OwnerUniform = BGFX_INVALID_HANDLE;
  bgfx::UniformHandle LensUniform = BGFX_INVALID_HANDLE;
  bgfx::UniformHandle ColourUniform = BGFX_INVALID_HANDLE;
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

  void ReloadConfiguration(const ConfigAppliedEvent& Event);
};

// gives Renderer this game's scene and what the scene needs of it, before its
// Init. the scene is Renderer's, and lasts until its Shutdown
WorldScene* InstallWorldScene(RenderSystem* Renderer);
