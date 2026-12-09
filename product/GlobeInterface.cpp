// Copyright (c) 2026 Henry Frodsham
#include "GlobeInterface.h"

#include <OgreHardwareBufferManager.h>
#include <OgreMeshManager.h>
#include <OgreResourceGroupManager.h>
#include <OgreSubMesh.h>

#include <chrono>  // NOLINT(build/c++11)
#include <future>  // NOLINT(build/c++11)
#include <utility>

#include "OgreConversions.h"
#include "RenderSystem.h"

namespace {
// the share of the build the tile work is worth, the rest being the vertex
// and index buffers. the two run back to back on the worker, so the bar has
// to be told which part of its travel each of them covers
constexpr float kTileGenerationShare = 0.9f;

// hand Globe::BuildVisualMeshData's buffers to Ogre as a mesh. this touches
// Ogre's resource managers, so it has to run on the render thread. it lives
// here rather than on Globe so the globe's data does not depend on Ogre
Ogre::MeshPtr UploadGlobeMesh(const VisualMeshBufferData& BufferData,
                              const Ogre::Vector3& Center, float Radius) {
  const Ogre::String meshName = "GlobeMesh";
  auto& meshMgr = Ogre::MeshManager::getSingleton();
  if (meshMgr.resourceExists(meshName)) {
    meshMgr.remove(meshName);
  }
  Ogre::MeshPtr mesh = meshMgr.createManual(
      meshName, Ogre::ResourceGroupManager::DEFAULT_RESOURCE_GROUP_NAME);

  Ogre::SubMesh* sub = mesh->createSubMesh();
  sub->useSharedVertices = false;

  const size_t vertexCount = BufferData.VertexCount;
  const size_t indexCount = BufferData.IndexData.size();

  Ogre::VertexData* vertexData = new Ogre::VertexData();
  sub->vertexData = vertexData;
  vertexData->vertexCount = vertexCount;

  Ogre::VertexDeclaration* decl = vertexData->vertexDeclaration;
  size_t offset = 0;
  decl->addElement(0, offset, Ogre::VET_FLOAT3, Ogre::VES_POSITION);
  offset += Ogre::VertexElement::getTypeSize(Ogre::VET_FLOAT3);
  decl->addElement(0, offset, Ogre::VET_FLOAT3, Ogre::VES_NORMAL);
  offset += Ogre::VertexElement::getTypeSize(Ogre::VET_FLOAT3);
  decl->addElement(0, offset, Ogre::VET_FLOAT3, Ogre::VES_DIFFUSE);

  Ogre::HardwareVertexBufferSharedPtr vBuf =
      Ogre::HardwareBufferManager::getSingleton().createVertexBuffer(
          offset + Ogre::VertexElement::getTypeSize(Ogre::VET_FLOAT3),
          vertexCount, Ogre::HardwareBuffer::HBU_STATIC_WRITE_ONLY);
  vBuf->writeData(0, vBuf->getSizeInBytes(), BufferData.VertexData.data(),
                  true);
  vertexData->vertexBufferBinding->setBinding(0, vBuf);

  sub->indexData->indexCount = indexCount;
  Ogre::HardwareIndexBufferSharedPtr iBuf =
      Ogre::HardwareBufferManager::getSingleton().createIndexBuffer(
          Ogre::HardwareIndexBuffer::IT_32BIT, indexCount,
          Ogre::HardwareBuffer::HBU_STATIC_WRITE_ONLY);
  iBuf->writeData(0, iBuf->getSizeInBytes(), BufferData.IndexData.data(),
                  true);
  sub->indexData->indexBuffer = iBuf;

  mesh->_setBounds(Ogre::AxisAlignedBox(Center - Ogre::Vector3(Radius * 1.2f),
                                        Center + Ogre::Vector3(Radius * 1.2f)));
  mesh->_setBoundingSphereRadius(Radius * 1.2f);
  mesh->load();

  return mesh;
}
}  // namespace

GlobeInterface::GlobeInterface()
    : CGlobe(nullptr),
      GlobeEntity(nullptr),
      GlobeSceneNode(nullptr),
      GlobeReporter(nullptr),
      GlobeConfig(nullptr),
      PendingGlobe(nullptr),
      GlobeVisible(false) {}

void GlobeInterface::Initialise() {
  GlobeReporter = new ErrorReporter();
  GlobeConfig = new ConfigManager("GlobeSettings", GlobeReporter);
}

// the worker is left entirely alone while it runs - the only thing this asks
// it is whether it is done, and the answer is acted on here so that every ogre
// call still happens on the render thread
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
      GlobeConfig->GetValueOrDefault<unsigned int>("NumSubdivisions");
  const unsigned int CreationSeed =
      GlobeConfig->GetValueOrDefault<unsigned int>("CreationSeed");
  const float PlanetRadius =
      GlobeConfig->GetValueOrDefault<float>("PlanetRadius");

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

  Ogre::MeshPtr GlobeMesh = UploadGlobeMesh(
      PendingMeshData, ToOgre(CGlobe->GetCenter()), CGlobe->GetRadius());
  PendingMeshData = VisualMeshBufferData();

  RenderSystem& RS = RenderSystem::GetInstance();

  GlobeSceneNode = RS.CreateSceneNode("GlobeNode");
  GlobeEntity = RS.CreateEntity("GlobeEntity", GlobeMesh->getName());

  InitialiseGlobeMaterials();

  GlobeSceneNode->attachObject(GlobeEntity);
  GlobeSceneNode->setPosition(ToOgre(CGlobe->GetCenter()));

  // the world is not on screen until the state that asked for it says so, and
  // it may already have said so while there was nothing to tell
  GlobeEntity->setVisible(GlobeVisible);

  GenerationProgress.store(1.f, std::memory_order_relaxed);
  GenerationState.store(GlobeGenerationState::Built);

  RS.RenderQueue->Enqueue(GlobeGeneratedEvent());
}

void GlobeInterface::InitialiseGlobeMaterials() {
  // reserve this area as a section to set up more complex materials in future
  GlobeEntity->setMaterialName("BaseWhiteNoLighting");
}

void GlobeInterface::ChangeGlobeVisibility(ChangeGlobeVisibilityEvent Event) {
  GlobeVisible = Event.Visible;

  if (GlobeEntity) {
    GlobeEntity->setVisible(GlobeVisible);
  }
}

Vec3 GlobeInterface::GetGlobeCentre() const {
  return CGlobe ? CGlobe->GetCenter() : Vec3::Zero();
}

float GlobeInterface::GetGlobeRadius() const {
  return CGlobe ? CGlobe->GetRadius() : DefaultRadius;
}

bool GlobeInterface::IsPointBeyondHorizon(const Vec3& Viewer,
                                          const Vec3& Point) const {
  // the same test the simulation's box select uses (SimMath.h)
  return IsBeyondHorizon(Viewer, Point, GetGlobeCentre(), GetGlobeRadius());
}
