// Copyright (c) 2026 Henry Frodsham
#include "render/GlobeInterface.h"

#include <chrono>  // NOLINT(build/c++11)
#include <future>  // NOLINT(build/c++11)
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "core/GameErrorManifest.h"

namespace {
// the share of the build the tile work is worth, the rest being the vertex
// and index buffers. the two run back to back on the worker, so the bar has
// to be told which part of its travel each of them covers
constexpr float kTileGenerationShare = 0.7f;

}  // namespace

GlobeInterface::GlobeInterface(EventQueue* Queue,
                               std::function<void(const Globe*)> Built)
    : RenderQueue(Queue), OnBuilt(std::move(Built)), GlobeVisible(false) {}

void GlobeInterface::Initialise() {
  GlobeReporter = std::make_unique<ErrorReporter>();
  GlobeConfig =
      std::make_unique<ConfigManager>("GlobeSettings", GlobeReporter.get());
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
  // render-only, so a networked match need not agree on it
  const unsigned int VisualRefinement =
      GlobeConfig->GetValueOrDefault<unsigned int>("VisualRefinement");

  // without them the world has no patches, and says why
  std::string Why;
  std::vector<DepositSpec> Deposits;
  if (auto Loaded = LoadDeposits(DefaultDepositsPath(), &Why)) {
    Deposits = std::move(*Loaded);
  } else {
    GlobeReporter->Report(
        ErrorDetail::CreateError(GameErrorCode::DEPOSITS_FAILED_LOAD, Why));
  }

  PendingGlobe = std::make_unique<Globe>();
  PendingGlobe->SetTransform(Vec3::Zero(), PlanetRadius);

  GenerationProgress.store(0.f, std::memory_order_relaxed);
  GenerationState.store(GlobeGenerationState::Building);

  GenerationTask = std::async(
      std::launch::async,
      [this, NumSubdivisions, CreationSeed, VisualRefinement,
       Deposits = std::move(Deposits)]() mutable {
        PendingGlobe->Generate(
            NumSubdivisions, CreationSeed,
            [this](float Fraction) {
              GenerationProgress.store(Fraction * kTileGenerationShare,
                                       std::memory_order_relaxed);
            },
            std::move(Deposits));

        PendingMeshData = PendingGlobe->BuildVisualMeshData(
            VisualRefinement, [this](float Fraction) {
              GenerationProgress.store(
                  kTileGenerationShare +
                      (Fraction * (1.f - kTileGenerationShare)),
                  std::memory_order_relaxed);
            });
        PendingChunks = SplitGlobe(&PendingMeshData);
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
    PendingGlobe.reset();
    GenerationState.store(GlobeGenerationState::NotBuilt);

    GlobeReporter->Report(ErrorDetail::CreateError(
        GameErrorCode::GLOBE_GENERATION_FAILED,
        fmt::format("the world could not be built \n original error: {}",
                    e.what())));
    return;
  }

  CGlobe = std::move(PendingGlobe);

  // drawn by WorldScene once it takes them, and only while GlobeVisible
  // says so, which the state that asked for the world may already have said
  BuiltMeshData = std::move(PendingMeshData);
  PendingMeshData = VisualMeshBufferData();
  BuiltChunks = std::move(PendingChunks);
  MeshDataWaiting = true;

  GenerationProgress.store(1.f, std::memory_order_relaxed);
  GenerationState.store(GlobeGenerationState::Built);

  RenderQueue->Enqueue(GlobeGeneratedEvent());
  // the simulation is sent it on its own inbox, rather than reading CGlobe
  OnBuilt(CGlobe.get());
}

bool GlobeInterface::TakeMeshData(VisualMeshBufferData* Out,
                                  GlobeChunks* Chunks) {
  if (!MeshDataWaiting || Out == nullptr || Chunks == nullptr) {
    return false;
  }
  *Out = std::move(BuiltMeshData);
  *Chunks = std::move(BuiltChunks);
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
