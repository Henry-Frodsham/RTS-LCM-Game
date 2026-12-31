// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <atomic>
#include <cstdint>
#include <functional>
#include <future>
#include <memory>  // NOLINT(build/c++11)
#include <optional>

#include "engine/core/ConfigManager.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "sim/Globe.h"
#include "render/GlobeChunks.h"
#include "render/GlobeEvent.h"
#include "engine/core/ErrorReporter.h"

// where a globe is in its build. a globe only exists once the game is being
// entered, so everything that reaches for one has to cope with there not being
// one yet - the accessors below answer with the defaults a globe would have
// rather than with a crash
enum class GlobeGenerationState { NotBuilt, Building, Built };

class GlobeInterface {
 public:
  // a globe is published as a GlobeGeneratedEvent on RenderQueue, and to
  // OnBuilt straight away
  GlobeInterface(EventQueue* RenderQueue,
                 std::function<void(const Globe*)> OnBuilt);

  void Initialise();

  void Update();

  // start building the globe, reading NumSubdivisions, CreationSeed and
  // PlanetRadius from GlobeSettings.json (see ConfigManager). the tile and
  // mesh work is handed to a worker thread and this returns immediately - the
  // finished data is picked up by Update, on the main thread, so the globe
  // is only ever published on the thread that draws it
  void BeginGeneration(GenerateGlobeEvent Event);

  // how far through the build is, between 0 and 1. read from whichever thread
  // is drawing the progress bar, hence the atomic
  float GetGenerationProgress() const;

  GlobeGenerationState GetGenerationState() const;

  // GlobeSettings has been rewritten by an options page. the three values it
  // holds are only read when a globe is built, so this reloads the file and
  // stops there - the new numbers are used by the next BeginGeneration
  void ReloadConfiguration();

  // in a match every machine must build the same globe, so the host's
  // settings are used in place of GlobeSettings.json's, whatever the options
  // pages say. before the game starts
  void FixSettings(uint32_t Seed, uint32_t Subdivisions, float Radius);

  void ChangeGlobeVisibility(ChangeGlobeVisibilityEvent Event);

  // the globe's own transform if there is a globe, and the transform one would
  // be built with if there is not, so a camera built before the world can
  // still be given sensible clip planes and orbit distances
  Vec3 GetGlobeCentre() const;

  float GetGlobeRadius() const;

  // whether the planet itself stands between Viewer and Point. the horizon
  // test for a sphere: a point is visible from a viewer outside the sphere
  // exactly when it lies in front of the plane the viewer's horizon circle
  // sits in, which reduces to one dot product against the radius squared.
  // exact for a point on the surface, which is where every unit stands
  //
  // anything that works out what a camera can actually see needs this - a box
  // select drawn near the limb would otherwise reach through the planet, and
  // a screen space health bar would float over the horizon attached to a unit
  // nobody can see. answers false when there is no globe to be hidden behind
  bool IsPointBeyondHorizon(const Vec3& Viewer, const Vec3& Point) const;

  const Globe* GetGlobe() const { return CGlobe.get(); }

  // the built globe's vertex and index buffers, and the chunks its indices are
  // in, handed over once: true, with both filled, the first time it is asked
  // after a build, and false after. WorldScene takes them to the GPU
  bool TakeMeshData(VisualMeshBufferData* Out, GlobeChunks* Chunks);

  // whether the state the game is in wants the globe on screen
  bool IsGlobeVisible() const { return GlobeVisible; }

 private:
  EventQueue* RenderQueue;
  std::function<void(const Globe*)> OnBuilt;

  std::unique_ptr<Globe> CGlobe;

  struct FixedSettings {
    uint32_t Seed;
    uint32_t Subdivisions;
    float Radius;
  };
  std::optional<FixedSettings> Fixed;

  std::unique_ptr<ErrorReporter> GlobeReporter;

  std::unique_ptr<ConfigManager> GlobeConfig;

  // the globe the worker is filling in. it is only published as CGlobe once it
  // is complete, so nothing can be handed a half built world
  std::unique_ptr<Globe> PendingGlobe;
  VisualMeshBufferData PendingMeshData;
  GlobeChunks PendingChunks;

  // the built globe's buffers, waiting for TakeMeshData
  VisualMeshBufferData BuiltMeshData;
  GlobeChunks BuiltChunks;
  bool MeshDataWaiting = false;

  std::future<void> GenerationTask;
  std::atomic<float> GenerationProgress{0.f};
  std::atomic<GlobeGenerationState> GenerationState{
      GlobeGenerationState::NotBuilt};

  // publish the worker's globe and keep its buffers for the renderer. only
  // ever called from Update, so only ever on the main thread
  void FinaliseGeneration();

  // whether the globe should be on screen. the state that decides it can say
  // so before there is a globe
  bool GlobeVisible;

  // the transform a globe is given when there is not one yet, so a camera
  // built at the menu is not built against zero
  static constexpr float DefaultRadius = 1.f;
};
