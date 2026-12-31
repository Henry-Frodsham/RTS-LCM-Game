// Copyright (c) 2026 Henry Frodsham
#include "render/WorldScene.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "core/GameErrorManifest.h"
#include "engine/core/PerfZones.h"
#include "engine/render/BgfxMath.h"
#include "render/GlobeLens.h"
#include "render/SceneColours.h"
#include "sim/InstanceInboxEvent.h"

namespace {
// half-width of the path preview ribbon, as a fraction of the globe radius -
// relative rather than a fixed world unit so it stays proportionate if the
// globe is ever resized
constexpr float kPathPreviewHalfWidthFraction = 0.01f;
// a road's ribbon: three quarters as wide as the zone line, lifted just
// clear of the ground along its normal
constexpr float kRoadHalfWidthFraction = 0.0018f;
constexpr float kRoadLiftFraction = 0.002f;
// the most vertices of roads one draw call takes, to fit a frame's scratch
// space
constexpr size_t kRoadVerticesPerDraw = 30000;
// a city's zone line: thinner than a path, and lifted off the ground so the
// terrain between its corners doesn't hide it
constexpr float kCityZoneHalfWidthFraction = 0.0015f;
constexpr float kCityZoneLiftFraction = 0.002f;
// the ground of a settlement being placed, clear of the terrain between its
// rings and of any zone line under it
constexpr float kPlacementLiftFraction = 0.004f;
// how far a house sinks into the ground, as a share of its own height. not of
// the globe's radius: a house is one size whatever the globe's, so a big
// globe would bury it
constexpr float kHouseSinkShare = 0.25f;
// each house's shade of kHouse, so a cluster of them doesn't read as one
// block: a few steps between darker and full
constexpr int kHouseShades = 4;
constexpr float kHouseDarkest = 0.75f;

// a line drawn by the GPU is a single-pixel hairline, which isn't visible
// enough for a move preview. this builds a flat ribbon (a triangle strip of
// quads lying on the surface) along the centreline instead, offsetting each
// point perpendicular to the path using the local "up" (radial direction
// from the globe centre) as an approximate surface normal
// Ups, if given, are each point's surface normal, so the ribbon lies along
// slopes rather than level with the globe's centre
std::vector<Vec3> BuildPathPreviewRibbon(
    const std::vector<Vec3>& Points, const Vec3& GlobeCentre, float HalfWidth,
    const std::vector<Vec3>* Ups = nullptr) {
  std::vector<Vec3> Strip;
  const size_t Count = Points.size();
  Strip.reserve(Count * 2);
  for (size_t i = 0; i < Count; ++i) {
    Vec3 Tangent;
    if (i == 0) {
      Tangent = Points[i + 1] - Points[i];
    } else if (i == Count - 1) {
      Tangent = Points[i] - Points[i - 1];
    } else {
      Tangent = Points[i + 1] - Points[i - 1];
    }
    if (Tangent.SquaredLength() < 1e-12f) {
      Tangent = Vec3::UnitX();
    }
    Tangent = Tangent.Normalised();

    const Vec3 Up = Ups != nullptr ? (*Ups)[i]
                                   : (Points[i] - GlobeCentre).Normalised();
    Vec3 Side = Tangent.Cross(Up);
    if (Side.SquaredLength() < 1e-12f) {
      Side = Tangent.Perpendicular();
    }
    Side = Side.Normalised() * HalfWidth;

    Strip.push_back(Points[i] - Side);
    Strip.push_back(Points[i] + Side);
  }
  return Strip;
}

// facing arrow dimensions, as fractions of globe radius - same convention as
// kPathPreviewHalfWidthFraction, so it stays proportionate if the globe is
// ever resized.
//
// the arrow is a solid extruded prism, not a flat shape, and that is the
// whole point of it. two earlier versions were flat: a triangle standing up
// above the unit's head, and a chevron lying down on the ground at its feet.
// a flat shape has no thickness to see, so how much of it reaches the screen
// depends entirely on the angle it is being looked at from - edge on it
// collapses to a line - and on a globe under an orbit camera only the one
// unit directly beneath the camera is ever seen square on. giving the arrow
// volume is what makes it read the same wherever it is on the planet and
// wherever the camera is
constexpr float kFacingArrowLengthFraction = 0.09f;
// the head, measured back from the tip. the rest is shaft
constexpr float kFacingArrowHeadLengthFraction = 0.035f;
constexpr float kFacingArrowHeadHalfWidthFraction = 0.022f;
constexpr float kFacingArrowShaftHalfWidthFraction = 0.008f;
// how thick the prism is through its extruded axis - the surface normal. this
// is the measurement a flat arrow did not have, and the reason this one keeps
// a silhouette when the camera drops towards the horizon
constexpr float kFacingArrowThicknessFraction = 0.009f;
// where the arrow is mounted on the unit, as a fraction of the unit's own
// measured mesh height. half way up puts it through the middle of the body,
// so it reads as protruding out of the unit rather than balanced on top of it
// or painted on the ground underneath it
constexpr float kFacingArrowMountFraction = 0.5f;

// emits both triangles of a quad, corners given in order around its edge.
// winding is deliberately not maintained: the arrow is drawn with no face
// culling and no lighting, so it is a solid silhouette seen from every side
// and has no back face to get the wrong way round
void AddArrowQuad(std::vector<Vec3>* Out, const Vec3& A, const Vec3& B,
                  const Vec3& C, const Vec3& D) {
  Out->insert(Out->end(), {A, B, C, A, C, D});
}

// builds the world orientation that points local +Z at Forward while
// keeping local +Y aligned to Up. used for the facing arrow, which needs an
// explicit orientation of its own rather than taking its unit's -
// RotateEntityToSurfaceNormal below only performs the minimal rotation from
// +Y to the surface normal, so the twist it leaves around that resulting
// axis is arbitrary and unrelated to movement direction
Quat ComputeFacingOrientation(Vec3 Forward, Vec3 Up) {
  Up = Up.Normalised();
  Vec3 Fwd = Forward - Up * Forward.Dot(Up);
  if (Fwd.SquaredLength() < 1e-8f) {
    Fwd = Up.Perpendicular();
  }
  Fwd = Fwd.Normalised();

  // right handed, so the three axes have to come out satisfying X = Y cross
  // Z and Y = Z cross X. taking them the other way round produces a mirrored
  // basis with a determinant of -1, which is not a rotation at all: FromAxes
  // assumes it has been handed a proper rotation matrix, and given a
  // reflection it returns nonsense - for a unit facing straight along +Z it
  // collapsed all the way to the identity
  const Vec3 Right = Up.Cross(Fwd).Normalised();
  Up = Fwd.Cross(Right);

  // normalised, as a scene node normalised the orientation it was given
  return Quat::FromAxes(Right, Up, Fwd).Normalised();
}

// the facing arrow's triangles in its own space: the outline in the XZ
// plane, pointing along +Z, extruded along Y
std::vector<Vec3> BuildFacingArrow(float Radius) {
  const float Length = Radius * kFacingArrowLengthFraction;
  const float HeadHalfWidth = Radius * kFacingArrowHeadHalfWidthFraction;
  const float ShaftHalfWidth = Radius * kFacingArrowShaftHalfWidthFraction;
  const float HalfThickness = Radius * kFacingArrowThicknessFraction * 0.5f;
  // where the shaft stops and the head starts. clamped so a badly tuned head
  // length can shorten the shaft to nothing but never invert the arrow
  const float ShaftEnd =
      std::max(0.f, Length - (Radius * kFacingArrowHeadLengthFraction));

  // the arrow outline in the local XZ plane, pointing along +Z, walked once
  // around its edge. local +Y is the surface normal, so extruding along Y
  // stands the prism up off the ground:
  //
  //   +--------------------------------------+
  //   |               tip (0, L)             |
  //   |                  /  |                |
  //   |    (-HW, ShaftEnd) -+- (HW, ShaftEnd)|
  //   |            (-SW, ShaftEnd)           |
  //   |                 |   |                |
  //   |            (-SW, 0) +  (SW, 0)       |
  //   +--------------------------------------+
  const Vec2 Outline[] = {
      {-ShaftHalfWidth, 0.f},       {ShaftHalfWidth, 0.f},
      {ShaftHalfWidth, ShaftEnd},   {HeadHalfWidth, ShaftEnd},
      {0.f, Length},                {-HeadHalfWidth, ShaftEnd},
      {-ShaftHalfWidth, ShaftEnd}};
  constexpr std::size_t OutlineCount = sizeof(Outline) / sizeof(Outline[0]);

  // the outline lifted to each face of the prism
  auto At = [HalfThickness](const Vec2& Point, float Side) {
    return Vec3(Point.x, HalfThickness * Side, Point.y);
  };

  std::vector<Vec3> Triangles;
  // the two flat faces. the outline is concave where the head overhangs the
  // shaft, so it is cut into the shaft rectangle plus the head triangle
  // rather than fanned from a single vertex
  for (const float Side : {1.f, -1.f}) {
    AddArrowQuad(&Triangles, At(Outline[0], Side), At(Outline[1], Side),
                 At(Outline[2], Side), At(Outline[6], Side));
    Triangles.insert(Triangles.end(), {At(Outline[3], Side),
                                       At(Outline[4], Side),
                                       At(Outline[5], Side)});
  }

  // and the wall joining them, one quad per outline edge. this is the part a
  // flat arrow does not have, and the part that is still there to be seen
  // when the camera drops towards the horizon
  for (std::size_t Index = 0; Index < OutlineCount; ++Index) {
    const Vec2& From = Outline[Index];
    const Vec2& To = Outline[(Index + 1) % OutlineCount];
    AddArrowQuad(&Triangles, At(From, 1.f), At(To, 1.f), At(To, -1.f),
                 At(From, -1.f));
  }
  return Triangles;
}

void SetVec4(bgfx::UniformHandle Uniform, float X, float Y, float Z, float W) {
  const float Value[4] = {X, Y, Z, W};
  bgfx::setUniform(Uniform, Value);
}

void SetColour(bgfx::UniformHandle Uniform, const Rgba& Colour) {
  SetVec4(Uniform, Colour.R, Colour.G, Colour.B, Colour.A);
}

// opaque, depth tested and culled the way Ogre's default pass was: clockwise
// faces, as seen, are the back
constexpr uint64_t kWriteColour = BGFX_STATE_WRITE_RGB | BGFX_STATE_WRITE_A;
constexpr uint64_t kDepth = BGFX_STATE_WRITE_Z | BGFX_STATE_DEPTH_TEST_LEQUAL;
constexpr uint64_t kCulled = BGFX_STATE_CULL_CW | BGFX_STATE_MSAA;
constexpr uint64_t kSolidState = kWriteColour | kDepth | kCulled;
// drawn over everything, whatever is in front of it, as FACING_ARROW and
// PATH_PREVIEW were: depth neither tested nor written, blended, no culling
constexpr uint64_t kBlended = kWriteColour | BGFX_STATE_BLEND_ALPHA;
constexpr uint64_t kOverlaidState = kBlended | BGFX_STATE_MSAA;
// the houses of a settlement being placed: blended, but with depth, so the
// far side of one doesn't show through its near side
constexpr uint64_t kGhostState = kBlended | kDepth | kCulled;
}  // namespace

WorldScene* InstallWorldScene(RenderSystem* Renderer) {
  RendererSetup Setup;
  // every selected unit's facing arrow (60 vertices) goes in the scratch
  // space once per viewport, so bgfx's 6 MB default runs out at about 2000
  // units in four viewports
  Setup.ScratchBytes = 32 << 20;
  Setup.MeshFolder = kMeshFolder;
  Renderer->Configure(std::move(Setup));
  auto Scene = std::make_unique<WorldScene>(Renderer);
  WorldScene* Installed = Scene.get();
  Renderer->SetScene(std::move(Scene));
  return Installed;
}

WorldScene::WorldScene(RenderSystem* Drawer)
    : Renderer(Drawer),
      GlobeInt(std::make_unique<GlobeInterface>(
          Drawer->RenderQueue.get(),
          [this](const Globe* Built) { AnnounceGlobe(Built); })),
      GlobeProgram(Drawer->AddProgram({"vs_globe", "fs_colour"})),
      UnitProgram(Drawer->AddProgram({"vs_unit", "fs_colour"})),
      OwnerOnlyProgram(Drawer->AddProgram({"vs_position", "fs_owner_only"})) {
  // the globe is not built here - the settings behind it are still on an
  // options page at this point, so it is built when the game is entered
  GlobeInt->Initialise();
}

void WorldScene::Listen(EventBus* RenderBus) {
  IndicatorControl = std::make_unique<UnitIndicatorController>(
      Renderer->GetOverlayController(), GlobeInt.get());

  // screen space unit indicators. one snapshot event per world tick rather
  // than one event per unit, see SyncUnitIndicatorsEvent
  RenderBus->Subscribe<SyncUnitIndicatorsEvent>(std::bind(
      &WorldScene::SyncUnitIndicators, this, std::placeholders::_1));
  RenderBus->Subscribe<SyncUnitBannersEvent>(std::bind(
      &WorldScene::SyncUnitBanners, this, std::placeholders::_1));

  // units' render objects
  RenderBus->Subscribe<CreateSceneNodeEvent>(std::bind(
      &WorldScene::CreateSceneNodeFromEvent, this, std::placeholders::_1));
  RenderBus->Subscribe<CreateUnitMeshEvent>(std::bind(
      &WorldScene::CreateEntityFromEvent, this, std::placeholders::_1));
  RenderBus->Subscribe<ScaleEntityEvent>(std::bind(
      &WorldScene::ScaleEntityFromEvent, this, std::placeholders::_1));
  RenderBus->Subscribe<SyncUnitMotionEvent>(
      std::bind(&WorldScene::SyncUnitMotion, this, std::placeholders::_1));
  RenderBus->Subscribe<SimTickEndedEvent>(std::bind(
      &WorldScene::EndUnitTick, this, std::placeholders::_1));
  RenderBus->Subscribe<RotateEntToSurfaceNormalEvent>(std::bind(
      &WorldScene::RotateEntityToSurfaceNormal, this, std::placeholders::_1));
  RenderBus->Subscribe<ChangeEntMaterialEvent>(std::bind(
      &WorldScene::ChangeEntityMaterial, this, std::placeholders::_1));
  RenderBus->Subscribe<ChangeUnitVisibilityEvent>(std::bind(
      &WorldScene::ChangeUnitVisibility, this, std::placeholders::_1));
  RenderBus->Subscribe<AddOwnerShipToEntEvent>(
      std::bind(&WorldScene::AddOwnerShipToEnt, this, std::placeholders::_1));
  RenderBus->Subscribe<DestroyUnitRenderObjectsEvent>(std::bind(
      &WorldScene::DestroyUnitRenderObjects, this, std::placeholders::_1));
  RenderBus->Subscribe<CreateFacingArrowEvent>(std::bind(
      &WorldScene::CreateFacingArrow, this, std::placeholders::_1));
  RenderBus->Subscribe<UpdateFacingArrowOrientationEvent>(
      std::bind(&WorldScene::UpdateFacingArrowOrientation, this,
                std::placeholders::_1));
  RenderBus->Subscribe<ChangeFacingArrowVisibilityEvent>(
      std::bind(&WorldScene::ChangeFacingArrowVisibility, this,
                std::placeholders::_1));
  // paths, roads and zones
  RenderBus->Subscribe<UpdatePathPreviewEvent>(
      std::bind(&WorldScene::UpdatePathPreview, this, std::placeholders::_1));
  RenderBus->Subscribe<RoadsLaidEvent>(
      std::bind(&WorldScene::AddRoads, this, std::placeholders::_1));
  RenderBus->Subscribe<UpdateCityZoneEvent>(
      std::bind(&WorldScene::UpdateCityZone, this, std::placeholders::_1));
  RenderBus->Subscribe<UpdateSettlementPreviewEvent>(std::bind(
      &WorldScene::UpdateSettlementPreview, this, std::placeholders::_1));

  // globe events
  RenderBus->Subscribe<ChangeGlobeVisibilityEvent>(std::bind(
      &GlobeInterface::ChangeGlobeVisibility, GlobeInt.get(),
      std::placeholders::_1));
  RenderBus->Subscribe<SetLensEvent>(
      std::bind(&WorldScene::SetLens, this, std::placeholders::_1));
  RenderBus->Subscribe<GenerateGlobeEvent>(std::bind(
      &GlobeInterface::BeginGeneration, GlobeInt.get(), std::placeholders::_1));
  RenderBus->Subscribe<GlobeGeneratedEvent>(std::bind(
      &WorldScene::ConfigureViewPortsForGlobe, this, std::placeholders::_1));
  RenderBus->Subscribe<ConfigAppliedEvent>(std::bind(
      &WorldScene::ReloadConfiguration, this, std::placeholders::_1));
}

void WorldScene::OnGpuReady() {
  Gpu = true;
  // units are drawn instanced, which Direct3D 11 and OpenGL 3.2 both have
  if ((bgfx::getCaps()->supported & BGFX_CAPS_INSTANCING) == 0) {
    SceneErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::RENDERER_FAILED_INIT, "no instancing: units won't draw"));
  }
  OwnerUniform = bgfx::createUniform("u_owner", bgfx::UniformType::Vec4);
  ColourUniform = bgfx::createUniform("u_colour", bgfx::UniformType::Vec4);
  LensUniform = bgfx::createUniform("u_lens", bgfx::UniformType::Vec4, 4);

  // as PackGlobeColours and PackRichness lay them out
  GlobeColourLayout.begin()
      .add(bgfx::Attrib::Color0, 4, bgfx::AttribType::Uint8, true)
      .end();
  GlobeRichnessLayout.begin()
      .add(bgfx::Attrib::Color1, 4, bgfx::AttribType::Uint8, true)
      .end();
  PositionLayout.begin()
      .add(bgfx::Attrib::Position, 3, bgfx::AttribType::Float)
      .end();
}

void WorldScene::OnViewPortCreated(ViewPortController* ViewPort) {
  ConfigureViewPortForGlobe(ViewPort);
}

// the bars have to be re-pinned every frame, not only when the units change -
// an orbiting camera moves every unit on screen without the world knowing
// anything happened. the render queue has been drained, so this frame's
// snapshot, and any destruction that came with it, has already landed
void WorldScene::Update(float TickAlpha) {
  {
    PERF_ZONE("render/PlaceUnits");
    PlaceUnitsBetweenTicks(TickAlpha);
  }
  {
    PERF_ZONE("render/GlobeUpdate");
    GlobeInt->Update();
  }
  {
    PERF_ZONE("render/UnitIndicators");
    if (IndicatorControl) IndicatorControl->Update(Renderer->ViewPortList());
  }
  if (Gpu) {
    PERF_ZONE("render/FacingArrows");
    CollectFacingArrows(UnitObjects, &ArrowScratch);
  }
}

void WorldScene::Upload() {
  VisualMeshBufferData GlobeData;
  if (GlobeInt->TakeMeshData(&GlobeData, &Chunks) &&
      GlobeData.VertexCount > 0) {
    DestroyGlobeBuffers();
    GlobeIndices = bgfx::createIndexBuffer(
        bgfx::copy(GlobeData.IndexData.data(),
                   static_cast<uint32_t>(GlobeData.IndexData.size() *
                                         sizeof(uint32_t))),
        BGFX_BUFFER_INDEX32);
    GlobeDeposits = GlobeInt->GetGlobe() != nullptr
                        ? GlobeInt->GetGlobe()->GetDeposits()
                        : std::vector<DepositSpec>{};
    GlobeVertices = bgfx::createVertexBuffer(
        bgfx::copy(GlobeData.Positions.data(),
                   static_cast<uint32_t>(GlobeData.Positions.size() *
                                         sizeof(float))),
        PositionLayout);
    const auto Bytes = [](const std::vector<uint8_t>& Data) {
      return bgfx::copy(Data.data(), static_cast<uint32_t>(Data.size()));
    };
    GlobeColours = bgfx::createVertexBuffer(Bytes(PackGlobeColours(GlobeData)),
                                            GlobeColourLayout);
    for (size_t i = 0; i < RichnessStreamCount(GlobeData); ++i) {
      GlobeRichness.push_back(bgfx::createVertexBuffer(
          Bytes(PackRichness(GlobeData, i)), GlobeRichnessLayout));
    }
  }
}

void WorldScene::Draw(const ViewPortController& ViewPort,
                      bgfx::ViewId SceneView) {
  const OrbitCamera& Camera = ViewPort.GetCamera();
  // the player whose viewport this is, for the owner-aware shaders. 0 for
  // the unclaimed menu viewport, as Ogre's viewingPlayerID was
  const float Viewer = static_cast<float>(ViewPort.GetViewerPlayerId());

  const ViewFrustum Frustum = ViewFrustum::FromViewProjection(
      Camera.ViewProjection(ViewPort.Aspect()));

  if (GlobeInt->IsGlobeVisible() && bgfx::isValid(GlobeVertices) &&
      bgfx::isValid(GlobeColours)) {
    float Model[16];
    ToBgfx(Mat4::FromTransform(GlobeInt->GetGlobeCentre(), Quat(), 1.f),
           Model);
    bgfx::setTransform(Model);
    bgfx::setVertexBuffer(0, GlobeVertices);
    bgfx::setVertexBuffer(1, GlobeColours);
    GlobeLens Lens = GlobeLensFor(GlobeDeposits, ActiveLens);
    if (Lens.Stream >= GlobeRichness.size()) Lens = GlobeLens();
    bgfx::setVertexBuffer(2, GlobeRichness[Lens.Stream]);
    const std::array<std::array<float, 4>, 4> LensValues = {
        Lens.Channel, Lens.Poorest, Lens.Richest, Lens.Rank};
    bgfx::setUniform(LensUniform, LensValues.data(),
                     static_cast<uint16_t>(LensValues.size()));
    bgfx::setState(kSolidState);
    for (const IndexRange& Range :
         VisibleGlobe(Chunks, Frustum, GlobeInt->GetGlobeCentre(),
                      Camera.Position())) {
      bgfx::setIndexBuffer(GlobeIndices, Range.First, Range.Count);
      // the rest of what is set serves the next range too
      bgfx::submit(SceneView, Renderer->GetProgram(GlobeProgram), 0,
                   BGFX_DISCARD_INDEX_BUFFER);
    }
    bgfx::discard();
  }

  // one instanced draw per mesh, of the units the camera can see
  CollectUnitInstances(UnitObjects, Renderer->GetMeshes(), Frustum,
                       &InstanceScratch);
  for (const auto& [MeshName, Instances] : InstanceScratch) {
    const LoadedMesh* Mesh = Renderer->FindMesh(MeshName);
    if (Instances.empty() || Mesh == nullptr ||
        !bgfx::isValid(Mesh->Vertices)) {
      continue;
    }
    constexpr uint16_t kStride = sizeof(UnitInstance);
    // whatever fits in the frame's instance space, if not all of them
    const uint32_t Count = bgfx::getAvailInstanceDataBuffer(
        static_cast<uint32_t>(Instances.size()), kStride);
    if (Count == 0) continue;
    bgfx::InstanceDataBuffer Buffer;
    bgfx::allocInstanceDataBuffer(&Buffer, Count, kStride);
    std::memcpy(Buffer.data, Instances.data(), Count * sizeof(UnitInstance));
    SetVec4(OwnerUniform, 0.f, Viewer, 0.f, 0.f);
    bgfx::setVertexBuffer(0, Mesh->Vertices);
    bgfx::setIndexBuffer(Mesh->Indices);
    bgfx::setInstanceDataBuffer(&Buffer);
    bgfx::setState(kSolidState);
    bgfx::submit(SceneView, Renderer->GetProgram(UnitProgram));
  }

  // what is drawn without a buffer of its own: the vertices go in bgfx's
  // per frame scratch space
  auto SubmitPositions = [&](const std::vector<Vec3>& Points,
                             const Mat4& Transform, float Owner,
                             const Rgba& Colour, uint64_t Primitive) {
    const uint32_t Count = static_cast<uint32_t>(Points.size());
    if (Count == 0 ||
        bgfx::getAvailTransientVertexBuffer(Count, PositionLayout) < Count) {
      return;
    }
    bgfx::TransientVertexBuffer Buffer;
    bgfx::allocTransientVertexBuffer(&Buffer, Count, PositionLayout);
    std::memcpy(Buffer.data, Points.data(), Count * sizeof(Vec3));
    float Model[16];
    ToBgfx(Transform, Model);
    bgfx::setTransform(Model);
    SetVec4(OwnerUniform, Owner, Viewer, 0.f, 0.f);
    SetColour(ColourUniform, Colour);
    bgfx::setVertexBuffer(0, &Buffer);
    bgfx::setState(kOverlaidState | Primitive);
    bgfx::submit(SceneView, Renderer->GetProgram(OwnerOnlyProgram));
  };

  for (const auto& [Owner, Arrows] : ArrowScratch) {
    SubmitPositions(Arrows, Mat4::Identity(), Owner,
                    SceneColours::kFacingArrow, 0);
  }

  // a selected city's zone line, on its owner's viewport. tested against
  // depth, so the globe hides it from the far side
  for (const auto& [Unit, Objects] : UnitObjects) {
    if (Objects.Material != "RED_UNIT" || Objects.Zone.Ribbon.empty()) continue;
    SubmitPositions(Objects.Zone.Ribbon, Mat4::Identity(), Objects.OwnerId,
                    SceneColours::kCityZone,
                    BGFX_STATE_PT_TRISTRIP | BGFX_STATE_DEPTH_TEST_LEQUAL);
  }

  // roads, a draw to a chunk
  for (const auto& [Owner, Chunks] : Roads) {
    for (const std::vector<Vec3>& Triangles : Chunks) {
      SubmitPositions(Triangles, Mat4::Identity(), static_cast<float>(Owner),
                      SceneColours::kRoad, BGFX_STATE_DEPTH_TEST_LEQUAL);
    }
  }

  for (const auto& [Owner, Preview] : SettlementPreviews) {
    if (Owner != ViewPort.GetViewerPlayerId()) continue;
    const Rgba& Colour = Preview.Valid ? SceneColours::kPlacementValid
                                       : SceneColours::kPlacementInvalid;
    SubmitPositions(Preview.Ground, Mat4::Identity(),
                    static_cast<float>(Owner), Colour,
                    BGFX_STATE_DEPTH_TEST_LEQUAL);
    const LoadedMesh* Mesh = Renderer->FindMesh(Preview.HouseMesh);
    if (Mesh == nullptr || !bgfx::isValid(Mesh->Vertices)) continue;
    for (const Mat4& House : Preview.Houses) {
      float Model[16];
      ToBgfx(House, Model);
      bgfx::setTransform(Model);
      SetVec4(OwnerUniform, static_cast<float>(Owner), Viewer, 0.f, 0.f);
      SetColour(ColourUniform, Colour);
      bgfx::setVertexBuffer(0, Mesh->Vertices);
      bgfx::setIndexBuffer(Mesh->Indices);
      bgfx::setState(kGhostState);
      bgfx::submit(SceneView, Renderer->GetProgram(OwnerOnlyProgram));
    }
  }

  for (const auto& [Owner, Preview] : PathPreviews) {
    if (!Preview.Visible) continue;
    SubmitPositions(Preview.Strip, Mat4::Identity(),
                    static_cast<float>(Owner), SceneColours::kPathPreview,
                    BGFX_STATE_PT_TRISTRIP);
  }
}

void WorldScene::ReleaseGpu() {
  GlobeInt.reset();
  // before the overlays it draws with
  IndicatorControl.reset();
  if (!Gpu) return;
  DestroyGlobeBuffers();
  for (bgfx::UniformHandle* Uniform :
       {&OwnerUniform, &ColourUniform, &LensUniform}) {
    if (bgfx::isValid(*Uniform)) bgfx::destroy(*Uniform);
    *Uniform = BGFX_INVALID_HANDLE;
  }
  Gpu = false;
}

void WorldScene::ReloadConfiguration(const ConfigAppliedEvent& Event) {
  if (Event.ConfigName == "GlobeSettings") GlobeInt->ReloadConfiguration();
}

Mat4 UnitRenderObjects::Transform() const {
  return Mat4::FromTransform(Position, Orientation, Scale);
}

Mat4 UnitRenderObjects::ArrowTransform() const {
  // a child placed in its parent's space, by the parent's scale and
  // orientation, but not turned by it
  return Mat4::FromTransform(
      Position + Orientation.Rotate(Arrow.Offset * Scale), Arrow.Orientation,
      Scale);
}

void WorldScene::SetLens(SetLensEvent Event) { ActiveLens = Event.Deposit; }

void WorldScene::DestroyGlobeBuffers() {
  if (bgfx::isValid(GlobeVertices)) bgfx::destroy(GlobeVertices);
  if (bgfx::isValid(GlobeColours)) bgfx::destroy(GlobeColours);
  if (bgfx::isValid(GlobeIndices)) bgfx::destroy(GlobeIndices);
  for (const bgfx::VertexBufferHandle Stream : GlobeRichness) {
    if (bgfx::isValid(Stream)) bgfx::destroy(Stream);
  }
  GlobeVertices = BGFX_INVALID_HANDLE;
  GlobeColours = BGFX_INVALID_HANDLE;
  GlobeIndices = BGFX_INVALID_HANDLE;
  GlobeRichness.clear();
}

void WorldScene::PublishCameraSnapshots() {
  // a copy goes to each instance, which keeps the latest on its own thread,
  // so nothing here is read from another thread. a viewport no instance
  // drives yet is skipped
  const Globe* Drawn = GlobeInt->GetGlobe();
  for (ViewPortController* Controller : Renderer->ViewPortList()) {
    EventQueue* Inbox = Controller->GetCameraInbox();
    if (Controller->GetControllingDevice() && Inbox) {
      Inbox->Enqueue(CameraFrameEvent(
          Controller->TakeCameraSnapshot(), Drawn,
          Renderer->GetOverlayController()->CoverOf(
              Controller->GetInstanceNumber())));
    }
  }
}

void WorldScene::SendGlobeTo(EventQueue* Inbox) {
  if (Inbox == nullptr) {
    return;
  }
  GlobeListeners.push_back(Inbox);
  if (const Globe* Built = GlobeInt->GetGlobe()) {
    Inbox->Enqueue(GlobeBuiltEvent(Built));
  }
}

void WorldScene::AnnounceGlobe(const Globe* Built) {
  for (EventQueue* Inbox : GlobeListeners) {
    Inbox->Enqueue(GlobeBuiltEvent(Built));
  }
}

SimulationLinks WorldScene::LinksForSimulation() {
  // a globe built after this is sent to the
  // simulation's LinkInbox, which Application hands to SendGlobeTo
  SimulationLinks Links;
  Links.RenderQueue = Renderer->RenderQueue.get();
  Links.World = GlobeInt->GetGlobe();
  return Links;
}

// clip planes and orbit distances are expressed as a fraction of the globe's
// radius rather than flat literals, so they stay correct however small/large
// the configured planet size is instead of assuming a unit-radius globe
void WorldScene::ConfigureViewPortForGlobe(ViewPortController* Controller) {
  constexpr float kNearClipRadiusFraction = 0.02f;
  constexpr float kFarClipRadiusFraction = 1000.0f;

  const float GlobeRadius = GlobeInt->GetGlobeRadius();

  Controller->SetClipDistances(GlobeRadius * kNearClipRadiusFraction,
                               GlobeRadius * kFarClipRadiusFraction);

  const float SurfaceRadius = GlobeRadius * (1.f + Globe::kHeightScale);
  Controller->SetOrbitDistanceLimits(
      SurfaceRadius * 1.3f,   // close enough to read a region's deposits
      SurfaceRadius * 6.0f);  // arbitrary max zoom-out
  Controller->InitOrbitCamera(GlobeInt->GetGlobeCentre(),
                              SurfaceRadius * 1.4f);  // low orbit
}

// every viewport that existed before the world did was sized against the globe
// that would be built rather than the one that was, so they are all measured
// again now there is something real to measure
void WorldScene::ConfigureViewPortsForGlobe(GlobeGeneratedEvent Event) {
  for (ViewPortController* Controller : Renderer->ViewPortList()) {
    ConfigureViewPortForGlobe(Controller);
  }
}

void WorldScene::PlaceUnitsBetweenTicks(float TickAlpha) {
  for (const entt::entity Unit : MovingUnits) {
    if (UnitRenderObjects* Objects = FindUnitObjects(Unit)) {
      Objects->Position = Objects->Motion.At(TickAlpha);
    }
  }
  if (PinsStale || !MovingUnits.empty()) {
    PinUnitIndicators();
    PinsStale = false;
  }
}

void WorldScene::PinUnitIndicators() {
  if (!IndicatorControl) {
    return;
  }
  std::vector<UnitIndicatorEntry> Pinned;
  Pinned.reserve(IndicatorSnapshot.size());

  for (UnitIndicatorEntry Entry : IndicatorSnapshot) {
    // a unit whose mesh hasn't been made yet has nothing to measure, and
    // nothing on screen for a bar to sit over either
    const UnitRenderObjects* Objects = FindUnitObjects(Entry.Unit);
    if (!Objects || !Objects->HasMesh()) continue;

    // where the unit is drawn this frame rather than where the tick left
    // it, so the bar stays over the unit as it walks between ticks
    Entry.Position = Objects->Position;

    // the unit is turned so its local +Y is the surface normal, so its top
    // is its height along Up from where the unit stands
    Entry.WorldAnchor =
        Entry.Position +
        Entry.Up * (Entry.Lift > 0.f ? Entry.Lift : Objects->MeshTop);
    Pinned.push_back(Entry);
  }

  IndicatorControl->SyncIndicators(SyncUnitIndicatorsEvent(std::move(Pinned)));

  // pinned in place rather than copied. last frame's preview banners go, as
  // they are over no unit
  std::vector<UnitBanner> Banners =
      PinBanners(IndicatorControl->TakeBanners(), UnitObjects);
  for (const auto& [Owner, Preview] : SettlementPreviews) {
    if (!Preview.Caption.empty()) {
      Banners.push_back(PreviewBanner(Owner, Preview));
    }
  }
  IndicatorControl->SyncBanners(std::move(Banners));
}

void CollectFacingArrows(
    const std::unordered_map<entt::entity, UnitRenderObjects>& Units,
    FacingArrowBatches* Out) {
  for (auto& [Owner, Arrows] : *Out) {
    Arrows.clear();
  }
  for (const auto& [Unit, Objects] : Units) {
    if (!Objects.HasArrow || !Objects.Arrow.Visible) continue;
    const Mat4 Transform = Objects.ArrowTransform();
    std::vector<Vec3>& Arrows = (*Out)[Objects.Arrow.OwnerId];
    for (const Vec3& Point : Objects.Arrow.Triangles) {
      Arrows.push_back(Transform.TransformPoint(Point));
    }
  }
}

Mat4 HouseTransform(const GroundPoint& House, float MeshHeight) {
  return Mat4::FromTransform(
      House.Position - House.Up * (MeshHeight * kHouseSinkShare),
      Quat::RotationBetween(Vec3::UnitY(), House.Up).Normalised(), 1.f);
}

void CollectUnitInstances(
    const std::unordered_map<entt::entity, UnitRenderObjects>& Units,
    const std::unordered_map<std::string, LoadedMesh>& Meshes,
    const ViewFrustum& Frustum, UnitInstanceBatches* Out) {
  for (auto& [Name, Instances] : *Out) {
    Instances.clear();
  }
  // most units share a mesh with the one before, which saves looking it and
  // its batch up by name again for every unit
  const std::string* LastName = nullptr;
  const LoadedMesh* Mesh = nullptr;
  std::vector<UnitInstance>* Batch = nullptr;
  for (const auto& [Unit, Objects] : Units) {
    const auto House = Objects.Zone.Houses.empty()
                           ? Meshes.end()
                           : Meshes.find(Objects.Zone.HouseMesh);
    if (House != Meshes.end()) {
      const LoadedMesh& Mesh = House->second;
      const Vec3 Middle = (Mesh.BoundsMin + Mesh.BoundsMax) * 0.5f;
      const float Reach = (Mesh.BoundsMax - Mesh.BoundsMin).Length() * 0.5f;
      for (size_t i = 0; i < Objects.Zone.Houses.size(); ++i) {
        const Mat4& Transform = Objects.Zone.Houses[i];
        if (!Frustum.Intersects(Transform.TransformPoint(Middle), Reach)) {
          continue;
        }
        UnitInstance Instance;
        ToBgfx(Transform, Instance.Model);
        const float Shade =
            kHouseDarkest + (1.f - kHouseDarkest) *
                                static_cast<float>(i % kHouseShades) /
                                static_cast<float>(kHouseShades - 1);
        Instance.ColourAndOwner[0] = SceneColours::kHouse.R * Shade;
        Instance.ColourAndOwner[1] = SceneColours::kHouse.G * Shade;
        Instance.ColourAndOwner[2] = SceneColours::kHouse.B * Shade;
        Instance.ColourAndOwner[3] = -1.f;
        (*Out)[Objects.Zone.HouseMesh].push_back(Instance);
      }
    }
    if (!Objects.HasMesh() || Objects.Hidden) continue;
    if (LastName == nullptr || *LastName != Objects.MeshName) {
      LastName = &Objects.MeshName;
      const auto Found = Meshes.find(Objects.MeshName);
      Mesh = Found == Meshes.end() ? nullptr : &Found->second;
      Batch = Mesh == nullptr ? nullptr : &(*Out)[Objects.MeshName];
    }
    if (Mesh == nullptr) continue;
    // the sphere round the mesh's box, carried with the unit
    const Mat4 Transform = Objects.Transform();
    const Vec3 Centre = Transform.TransformPoint(
        (Mesh->BoundsMin + Mesh->BoundsMax) * 0.5f);
    const float Radius =
        (Mesh->BoundsMax - Mesh->BoundsMin).Length() * 0.5f * Objects.Scale;
    if (!Frustum.Intersects(Centre, Radius)) continue;

    UnitInstance Instance;
    ToBgfx(Transform, Instance.Model);
    const Rgba Colour = Mesh->Tint && Objects.Material == "WHITE"
                            ? *Mesh->Tint
                            : SceneColours::OwnedUnitColour(Objects.Material);
    Instance.ColourAndOwner[0] = Colour.R;
    Instance.ColourAndOwner[1] = Colour.G;
    Instance.ColourAndOwner[2] = Colour.B;
    Instance.ColourAndOwner[3] = Objects.OwnerId;
    Batch->push_back(Instance);
  }
}

const SettlementPreviewObject* WorldScene::GetSettlementPreview(
    int OwnerId) const {
  auto Found = SettlementPreviews.find(OwnerId);
  return Found == SettlementPreviews.end() ? nullptr : &Found->second;
}

const std::vector<std::vector<Vec3>>* WorldScene::GetRoads(
    int OwnerId) const {
  const auto Found = Roads.find(OwnerId);
  return Found == Roads.end() ? nullptr : &Found->second;
}

const PathPreviewObject* WorldScene::GetPathPreview(int OwnerId) const {
  auto Found = PathPreviews.find(OwnerId);
  return Found == PathPreviews.end() ? nullptr : &Found->second;
}

UnitRenderObjects* WorldScene::FindUnitObjects(entt::entity Unit) {
  auto Found = UnitObjects.find(Unit);
  return Found == UnitObjects.end() ? nullptr : &Found->second;
}

const UnitRenderObjects* WorldScene::GetUnitRenderObjects(
    entt::entity Unit) const {
  auto Found = UnitObjects.find(Unit);
  return Found == UnitObjects.end() ? nullptr : &Found->second;
}

void WorldScene::CreateSceneNodeFromEvent(CreateSceneNodeEvent Event) {
  // a fresh entry, replacing any left by an earlier owner of this exact
  // entity value (only possible once a registry has been thrown away). the
  // name is only a label, so two units with the same one are still two
  if (Event.Owner != entt::null) {
    UnitRenderObjects Objects;
    Objects.NodeName = Event.NodeName;
    Objects.Position = Event.Position;
    Objects.Motion = TickPositions(Event.Position);
    UnitObjects[Event.Owner] = std::move(Objects);
  }
}

void WorldScene::CreateEntityFromEvent(CreateUnitMeshEvent Event) {
  UnitRenderObjects* Objects = FindUnitObjects(Event.Owner);
  if (!Objects) {
    SceneErrorReporter.Report(ErrorDetail::CreateError(
        GameErrorCode::SCENE_NODE_DOESNT_EXIST,
        fmt::format("entity {} had no render objects to give a mesh to",
                    Event.EntityName)));
    return;
  }

  if (!Renderer->EnsureMeshLoaded(Event.MeshName)) {
    return;  // reported. the unit is there, it just isn't drawn
  }

  Objects->MeshName = Event.MeshName;
  Objects->MeshLabel = Event.EntityName;
  Objects->MeshTop = Renderer->FindMesh(Event.MeshName)->BoundsMax.y;
}

void UnitRenderObjects::StandOn(const Vec3& Normal) {
  Orientation = HasHeading ? ComputeFacingOrientation(Heading, Normal)
                           : Quat::RotationBetween(Vec3::UnitY(), Normal)
                                 .Normalised();
}

void WorldScene::RotateEntityToSurfaceNormal(
    RotateEntToSurfaceNormalEvent Event) {
  UnitRenderObjects* Objects = FindUnitObjects(Event.Unit);
  if (!Objects) return;

  // Event.SurfaceNormal now comes straight from GlobeRayHit::SurfaceNormal,
  // i.e. the actual face normal of the triangle that was hit - this already
  // accounts for per-tile elevation, unlike the old sphere-radial normal.
  Objects->StandOn(Event.SurfaceNormal);
}

void WorldScene::SyncUnitMotion(const SyncUnitMotionEvent& Event) {
  for (const UnitMotion& Moved : Event.Moves) {
    UnitRenderObjects* Objects = FindUnitObjects(Moved.Unit);
    if (!Objects) continue;
    // the unit itself is moved each frame, see PlaceUnitsBetweenTicks
    Objects->Motion.MoveTo(Moved.Position);
    MovingUnits.insert(Moved.Unit);
    if (Moved.Turned) {
      Objects->Heading = Moved.Forward;
      Objects->HasHeading = true;
    }
    Objects->StandOn(Moved.Up);
    if (Moved.Turned && Objects->HasArrow) {
      Objects->Arrow.Orientation = Objects->Orientation;
    }
  }
}

void WorldScene::EndUnitTick(SimTickEndedEvent) {
  std::vector<entt::entity> Arrived;
  for (const entt::entity Unit : MovingUnits) {
    UnitRenderObjects* Objects = FindUnitObjects(Unit);
    if (Objects) Objects->Motion.EndTick();
    if (!Objects || Objects->Motion.Still()) {
      Arrived.push_back(Unit);
      if (Objects) Objects->Position = Objects->Motion.Current;
    }
  }
  for (const entt::entity Unit : Arrived) MovingUnits.erase(Unit);
  PinsStale = PinsStale || !Arrived.empty();
}

void WorldScene::ScaleEntityFromEvent(ScaleEntityEvent Event) {
  // to make my life easier ill just be scaling every axis
  for (auto& [Unit, Objects] : UnitObjects) {
    if (Objects.MeshLabel == Event.EntName) {
      Objects.Scale *= Event.NewScale;
      return;
    }
  }
}

void WorldScene::DestroyUnitRenderObjects(
    DestroyUnitRenderObjectsEvent Event) {
  UnitObjects.erase(Event.Unit);
}

void WorldScene::SyncUnitIndicators(SyncUnitIndicatorsEvent Event) {
  IndicatorSnapshot = std::move(Event.Entries);
  PinsStale = true;
}

void WorldScene::SyncUnitBanners(const SyncUnitBannersEvent& Event) {
  if (IndicatorControl) IndicatorControl->SyncBanners(Event.Banners);
  PinsStale = true;
}

UnitBanner PreviewBanner(int Owner, const SettlementPreviewObject& Preview) {
  // wide enough for "Mountain, coastal"
  constexpr float kWidthInHeights = 6.5f;
  UnitBanner Banner;
  Banner.Position = Preview.Middle.Position;
  Banner.Up = Preview.Middle.Up;
  Banner.Clears = Preview.Edge;
  Banner.Caption = Preview.Caption;
  Banner.Owner = Owner;
  Banner.ShownTo = Owner;
  Banner.WidthInHeights = kWidthInHeights;
  return Banner;
}

std::vector<UnitBanner> PinBanners(
    std::vector<UnitBanner> Banners,
    const std::unordered_map<entt::entity, UnitRenderObjects>& Units) {
  size_t Kept = 0;
  for (size_t Index = 0; Index < Banners.size(); ++Index) {
    const auto Found = Units.find(Banners[Index].Entity);
    if (Found == Units.end() || Found->second.Hidden) continue;
    if (Kept != Index) Banners[Kept] = std::move(Banners[Index]);
    Banners[Kept++].Position = Found->second.Position;
  }
  Banners.resize(Kept);
  return Banners;
}

void WorldScene::CreateFacingArrow(CreateFacingArrowEvent Event) {
  UnitRenderObjects* Objects = FindUnitObjects(Event.Owner);
  if (!Objects || !Objects->HasMesh()) {
    SceneErrorReporter.Report(ErrorDetail::CreateError(
        GameErrorCode::SCENE_NODE_DOESNT_EXIST,
        "a facing arrow was asked for a unit with no render objects and "
        "mesh"));
    return;
  }

  FacingArrowObject& Arrow = Objects->Arrow;
  Arrow.Triangles = BuildFacingArrow(GlobeInt->GetGlobeRadius());
  // mounted half way up the unit's own measured mesh, so the arrow comes out
  // through the side of the body. measuring the mesh rather than picking a
  // globe-relative offset is what keeps this right across unit meshes of
  // different sizes, the same reason the health bar anchor measures it too
  Arrow.Offset = Vec3(0.f, Objects->MeshTop * kFacingArrowMountFraction, 0.f);
  // it moves with the unit, but its orientation is fully its own - see
  // ComputeFacingOrientation for why. nothing here is ever recomputed
  // against the camera: the arrow is world space geometry with a fixed
  // orientation, so it holds the same shape and the same place on the unit
  // however the viewer moves
  Arrow.Orientation =
      ComputeFacingOrientation(Event.WorldForward, Event.WorldUp);
  // drawn on the owning player's viewport only (fs_owner_only), the same way
  // a unit's selection colour and a path preview are
  Arrow.OwnerId = static_cast<float>(Event.OwnerID);
  Arrow.Visible = false;
  Objects->HasArrow = true;
}

void WorldScene::UpdateFacingArrowOrientation(
    UpdateFacingArrowOrientationEvent Event) {
  UnitRenderObjects* Objects = FindUnitObjects(Event.Unit);
  if (!Objects || !Objects->HasArrow) return;
  Objects->Arrow.Orientation =
      ComputeFacingOrientation(Event.WorldForward, Event.WorldUp);
}

void WorldScene::ChangeFacingArrowVisibility(
    ChangeFacingArrowVisibilityEvent Event) {
  UnitRenderObjects* Objects = FindUnitObjects(Event.Unit);
  if (!Objects || !Objects->HasArrow) return;
  Objects->Arrow.Visible = Event.Visible;
}

void WorldScene::ChangeEntityMaterial(ChangeEntMaterialEvent Event) {
  UnitRenderObjects* Objects = FindUnitObjects(Event.Unit);
  // a city with no mesh still has its zone line shown while selected
  if (!Objects) return;
  if (Event.MatName != "WHITE" && Event.MatName != "RED_UNIT") {
    SceneErrorReporter.Report(ErrorDetail::CreateError(
        ErrorCode::MATERIAL_NOT_FOUND,
        fmt::format("a unit can be WHITE or RED_UNIT, not {}",
                    Event.MatName)));
    return;
  }
  Objects->Material = Event.MatName;
}

void WorldScene::ChangeUnitVisibility(ChangeUnitVisibilityEvent Event) {
  UnitRenderObjects* Objects = FindUnitObjects(Event.Unit);
  if (!Objects) return;
  Objects->Hidden = !Event.Visible;
}

void WorldScene::AddOwnerShipToEnt(AddOwnerShipToEntEvent Event) {
  UnitRenderObjects* Objects = FindUnitObjects(Event.Unit);
  if (!Objects) return;
  Objects->OwnerId = static_cast<float>(Event.OwnershipId);
}

void WorldScene::UpdatePathPreview(UpdatePathPreviewEvent Event) {
  PathPreviewObject& Preview = PathPreviews[Event.OwnerID];

  if (!Event.Visible || Event.Points.size() < 2) {
    Preview.Visible = false;
    return;
  }

  const float HalfWidth =
      GlobeInt->GetGlobeRadius() *
      (Event.Road ? kRoadHalfWidthFraction : kPathPreviewHalfWidthFraction);
  Preview.Strip = BuildPathPreviewRibbon(Event.Points,
                                         GlobeInt->GetGlobeCentre(), HalfWidth);
  Preview.Visible = true;
}

void WorldScene::AddRoads(RoadsLaidEvent Event) {
  if (Event.Clear) {
    Roads.clear();
    return;
  }
  const float Radius = GlobeInt->GetGlobeRadius();
  const Vec3 Centre = GlobeInt->GetGlobeCentre();
  std::vector<std::vector<Vec3>>& Chunks = Roads[Event.OwnerID];
  for (const std::vector<GroundPoint>& Stretch : Event.Stretches) {
    if (Stretch.size() < 2) continue;
    // lifted off the ground along its normal, and lying along its slope, as
    // the zone line is
    std::vector<Vec3> Line;
    std::vector<Vec3> Ups;
    for (const GroundPoint& Point : Stretch) {
      Line.push_back(Point.Position + Point.Up * (Radius * kRoadLiftFraction));
      Ups.push_back(Point.Up);
    }
    const std::vector<Vec3> Strip = BuildPathPreviewRibbon(
        Line, Centre, Radius * kRoadHalfWidthFraction, &Ups);
    // each pair of strip corners to the next as two triangles, in a chunk
    // with room for all of them
    const size_t Vertices = (Strip.size() / 2 - 1) * 6;
    if (Chunks.empty() ||
        Chunks.back().size() + Vertices > kRoadVerticesPerDraw) {
      Chunks.emplace_back();
    }
    for (size_t i = 0; i + 3 < Strip.size(); i += 2) {
      for (const size_t Corner : {0, 1, 2, 2, 1, 3}) {
        Chunks.back().push_back(Strip[i + Corner]);
      }
    }
  }
}

void WorldScene::UpdateCityZone(UpdateCityZoneEvent Event) {
  UnitRenderObjects* Objects = FindUnitObjects(Event.City);
  if (!Objects) return;
  CityZoneObject& Zone = Objects->Zone;
  const float Radius = GlobeInt->GetGlobeRadius();
  // lifted off the ground along its normal, and lying along its slope
  std::vector<Vec3> Line;
  std::vector<Vec3> Ups;
  for (const GroundPoint& Point : Event.Outline) {
    Line.push_back(Point.Position +
                   Point.Up * (Radius * kCityZoneLiftFraction));
    Ups.push_back(Point.Up);
  }
  Zone.Ribbon = Line.size() < 2 ? std::vector<Vec3>{}
                                : BuildPathPreviewRibbon(
                                      Line, GlobeInt->GetGlobeCentre(),
                                      Radius * kCityZoneHalfWidthFraction,
                                      &Ups);
  // houses with no mesh to draw them in are left out, reported
  Zone.Houses.clear();
  Zone.HouseMesh.clear();
  if (Event.HouseMesh.empty() ||
      !Renderer->EnsureMeshLoaded(Event.HouseMesh)) {
    return;
  }
  Zone.HouseMesh = Event.HouseMesh;
  const float Height = Renderer->FindMesh(Event.HouseMesh)->BoundsMax.y;
  for (const GroundPoint& House : Event.Houses) {
    Zone.Houses.push_back(HouseTransform(House, Height));
  }
}

void WorldScene::UpdateSettlementPreview(UpdateSettlementPreviewEvent Event) {
  if (Event.Rings.empty()) {
    SettlementPreviews.erase(Event.OwnerID);
    return;
  }
  SettlementPreviewObject& Preview = SettlementPreviews[Event.OwnerID];
  Preview = {};
  Preview.Valid = Event.Valid;
  Preview.Caption = std::move(Event.Caption);
  // the first ring is the middle itself
  if (!Event.Rings[0].empty()) Preview.Middle = Event.Rings[0][0];
  for (const GroundPoint& Point : Event.Rings.back()) {
    Preview.Edge.push_back(Point.Position);
  }
  const float Lift = GlobeInt->GetGlobeRadius() * kPlacementLiftFraction;
  const auto Lifted = [Lift](const GroundPoint& Point) {
    return Point.Position + Point.Up * Lift;
  };
  // each ring to the next as two triangles a corner
  for (size_t Ring = 0; Ring + 1 < Event.Rings.size(); ++Ring) {
    const std::vector<GroundPoint>& In = Event.Rings[Ring];
    const std::vector<GroundPoint>& Out = Event.Rings[Ring + 1];
    for (size_t i = 0; i + 1 < std::min(In.size(), Out.size()); ++i) {
      const Vec3 A = Lifted(In[i]), B = Lifted(Out[i]);
      const Vec3 C = Lifted(Out[i + 1]), D = Lifted(In[i + 1]);
      Preview.Ground.insert(Preview.Ground.end(), {A, B, C, A, C, D});
    }
  }
  if (Event.HouseMesh.empty() ||
      !Renderer->EnsureMeshLoaded(Event.HouseMesh)) {
    return;
  }
  Preview.HouseMesh = Event.HouseMesh;
  const float Height = Renderer->FindMesh(Event.HouseMesh)->BoundsMax.y;
  for (const GroundPoint& House : Event.Houses) {
    Preview.Houses.push_back(HouseTransform(House, Height));
  }
}
