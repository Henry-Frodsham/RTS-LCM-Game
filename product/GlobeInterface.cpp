// Copyright (c) 2026 Henry Frodsham
#include "GlobeInterface.h"

#include <chrono>  // NOLINT(build/c++11)
#include <future>  // NOLINT(build/c++11)
#include <utility>

#include "RenderSystem.h"

namespace {
// the share of the build the tile work is worth, the rest being the vertex
// and index buffers. the two run back to back on the worker, so the bar has
// to be told which part of its travel each of them covers
constexpr float kTileGenerationShare = 0.9f;

}  // namespace

GlobeInterface::GlobeInterface()
    : CGlobe(nullptr),
      GlobeReporter(nullptr),
      GlobeConfig(nullptr),
      PendingGlobe(nullptr),
      GlobeVisible(false) {}

void GlobeInterface::Initialise() {
  GlobeReporter = new ErrorReporter();
  GlobeConfig = new ConfigManager("GlobeSettings", GlobeReporter);
}

// the worker is left entirely alone while it runs - the only thing this asks
// it is whether it is done, and the answer is acted on here, on the render
// thread
void GlobeInterface::Update() {
  if (GenerationState.load() != GlobeGenerationState::Building) {
    return;
  }

  if (!GenerationTask.valid() ||
      GenerationTask.wait_for(std::chrono::seconds(0)) !=
          std::future_status::ready) {
    return;
  }

  FinaliseGeneration();
}

void GlobeInterface::ReloadConfiguration() {
  if (GlobeConfig) {
    GlobeConfig->LoadOrReload();
  }
}

// the settings are read here rather than on the worker, so the world that gets
// built is the one the options page had applied when play was pressed rather
// than whatever the file says by the time the thread gets around to it
void GlobeInterface::BeginGeneration(GenerateGlobeEvent Event) {
  // a globe is built once, when the game is entered. there is no route back to
  // the menu to change the settings and ask for another one yet, and rebuilding
  // under a world full of units standing on the old tiles is not a rebuild
  if (GenerationState.load() != GlobeGenerationState::NotBuilt) {
    return;
  }

  const unsigned int NumSubdivisions =
      Fixed ? Fixed->Subdivisions
            : GlobeConfig->GetValueOrDefault<unsigned int>("NumSubdivisions");
  const unsigned int CreationSeed =
      Fixed ? Fixed->Seed
            : GlobeConfig->GetValueOrDefault<unsigned int>("CreationSeed");
  const float PlanetRadius =
      Fixed ? Fixed->Radius
            : GlobeConfig->GetValueOrDefault<float>("PlanetRadius");

  PendingGlobe = new Globe();
  PendingGlobe->SetTransform(Vec3::Zero(), PlanetRadius);

  GenerationProgress.store(0.f, std::memory_order_relaxed);
  GenerationState.store(GlobeGenerationState::Building);

  GenerationTask = std::async(
      std::launch::async, [this, NumSubdivisions, CreationSeed]() {
        PendingGlobe->Generate(
            NumSubdivisions, CreationSeed, [this](float Fraction) {
              GenerationProgress.store(Fraction * kTileGenerationShare,
                                       std::memory_order_relaxed);
            });

        PendingMeshData =
            PendingGlobe->BuildVisualMeshData([this](float Fraction) {
              GenerationProgress.store(
                  kTileGenerationShare +
                      (Fraction * (1.f - kTileGenerationShare)),
                  std::memory_order_relaxed);
            });
      });
}

float GlobeInterface::GetGenerationProgress() const {
  return GenerationProgress.load(std::memory_order_relaxed);
}

GlobeGenerationState GlobeInterface::GetGenerationState() const {
  return GenerationState.load();
}

// the worker's exceptions are rethrown by get(), so a failed build is reported
// the same way anything else here is rather than taking the process with it
void GlobeInterface::FinaliseGeneration() {
  try {
    GenerationTask.get();
  } catch (const std::exception& e) {
    delete PendingGlobe;
    PendingGlobe = nullptr;
    GenerationState.store(GlobeGenerationState::NotBuilt);

    GlobeReporter->Report(ErrorDetail::CreateError(
        ErrorCode::GLOBE_GENERATION_FAILED,
        fmt::format("the world could not be built \n original error: {}",
                    e.what())));
    return;
  }

  CGlobe = PendingGlobe;
  PendingGlobe = nullptr;

  // drawn by RenderSystem once it takes them, and only while GlobeVisible
  // says so, which the state that asked for the world may already have said
  BuiltMeshData = std::move(PendingMeshData);
  PendingMeshData = VisualMeshBufferData();
  MeshDataWaiting = true;

  RenderSystem& RS = RenderSystem::GetInstance();

  GenerationProgress.store(1.f, std::memory_order_relaxed);
  GenerationState.store(GlobeGenerationState::Built);

  RS.RenderQueue->Enqueue(GlobeGeneratedEvent());
  // the simulation is sent it on its own inbox, rather than reading CGlobe
  RS.AnnounceGlobe(CGlobe);
}

bool GlobeInterface::TakeMeshData(VisualMeshBufferData* Out) {
  if (!MeshDataWaiting || Out == nullptr) {
    return false;
  }
  *Out = std::move(BuiltMeshData);
  BuiltMeshData = VisualMeshBufferData();
  MeshDataWaiting = false;
  return true;
}

void GlobeInterface::ChangeGlobeVisibility(ChangeGlobeVisibilityEvent Event) {
  GlobeVisible = Event.Visible;
}

Vec3 GlobeInterface::GetGlobeCentre() const {
  return CGlobe ? CGlobe->GetCenter() : Vec3::Zero();
}

void GlobeInterface::FixSettings(uint32_t Seed, uint32_t Subdivisions,
                                 float Radius) {
  Fixed = FixedSettings{Seed, Subdivisions, Radius};
}

float GlobeInterface::GetGlobeRadius() const {
  return CGlobe ? CGlobe->GetRadius() : DefaultRadius;
}

bool GlobeInterface::IsPointBeyondHorizon(const Vec3& Viewer,
                                          const Vec3& Point) const {
  // the same test the simulation's box select uses (SimMath.h)
  return IsBeyondHorizon(Viewer, Point, GetGlobeCentre(), GetGlobeRadius());
}
