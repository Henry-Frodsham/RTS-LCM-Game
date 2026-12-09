// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <OGRE/Bites/OgreWindowEventUtilities.h>
#include <OGRE/Ogre.h>
#include <OGRE/Overlay/OgreOverlaySystem.h>
#include <SDL3/SDL.h>
#include <Windows.h>

#include <filesystem>  // NOLINT(build/c++17)
#include <iostream>
#include <mutex>  // NOLINT(build/c++11)
#include <string>
#include <unordered_map>
#include <vector>

#include "ConfigEvent.h"
#include "ConfigManager.h"
#include "CursorRay.h"
#include "ErrorReporter.h"
#include "EventBus.h"
#include "EventQueue.h"
#include "GlobeEvent.h"
#include "GlobeInterface.h"
#include "UnitIndicatorController.h"
#include "OverlayController.h"
#include "OverlayEvent.h"
#include "RenderEvent.h"
#include "RenderQueryFlags.h"
#include "SimulationLinks.h"
#include "TickInterpolation.h"
#include "ViewPortController.h"
#include "ViewPortUpdateEvent.h"
#include "ViewPortUpdateListener.h"
#include "WorldEvent.h"

// the window the game asked for, as VideoSettings has it
struct WindowDescription {
  std::string Name;
  unsigned int Width = 0;
  unsigned int Height = 0;
  bool FullScreen = false;
};

// everything the render side has made for one unit. the facing arrow hangs
// off Node, and Mesh is attached to it, so destroying Node takes all of it
struct UnitRenderObjects {
  Ogre::SceneNode* Node = nullptr;
  Ogre::Entity* Mesh = nullptr;
  Ogre::SceneNode* ArrowNode = nullptr;
  Ogre::ManualObject* ArrowObject = nullptr;
  // where the simulation had the unit at the end of the last two ticks. Node
  // is placed between them every frame (PlaceUnitsBetweenTicks)
  TickPositions Motion;
};

// base rendering system in singleton pattern
// responsible for attaching models to the main game map, and for creating
// viewports
class RenderSystem {
 private:
  RenderSystem();
  ~RenderSystem();

  bool IsInit = false;

  float DeltaTime;

  std::chrono::steady_clock::time_point LastFrameTime;

  Ogre::Root* OgreRoot;

  Ogre::SceneManager* SceneManager;

  SDL_Window* SDLWindow;

  Ogre::OverlaySystem* OverlaySystem;

  OverlayController* OverlayControl;

  UnitIndicatorController* IndicatorControl;

  Ogre::RenderWindow* PrimaryWindow;

  ErrorReporter RenderErrorReporter;

  ViewPortController* DefaultViewPort;

  ViewPortUpdateListener* ViewPortListener;

  GlobeInterface* GlobeInt;

  // each player's hold-to-preview path line, by player id, made on first
  // use. one each so that two players previewing at once don't redraw one
  // line between them, and one player's hide leaves the others' alone.
  // PATH_PREVIEW.material still discards the fragment per-viewport based on
  // ownerID vs viewingPlayerID, the same mechanism RED_UNIT/WHITE use for the
  // selection highlight (see AddOwnerShipToEnt)
  std::unordered_map<int, Ogre::ManualObject*> PathPreviewLines;

  WindowDescription RenderWindowSettings;

  EventBus* RenderBus;

  ConfigManager* RenderConfig;

  // ogre has direct ownership of the viewport so cant use direct ownership
  std::vector<ViewPortController*> ViewPorts;

  // each unit's render objects, by the unit's entity. the only place they are
  // held: events from the world side name the unit, never the objects. only
  // touched on the thread that drains RenderQueue
  std::unordered_map<entt::entity, UnitRenderObjects> UnitObjects;

  // each claimed viewport's camera as it was last drawn, by the device that
  // controls it. written by PublishCameraSnapshots on the render thread and
  // read by instance threads, hence the lock
  mutable std::mutex CameraSnapshotMutex;
  std::unordered_map<const InputDevice*, CameraSnapshot> CameraSnapshots;

  // the entry for Unit, or null if the render side holds nothing for it
  UnitRenderObjects* FindUnitObjects(entt::entity Unit);

  void InitRenderResponsibility();

  void InitBasicResourceGroups();

  // re-pins every on screen unit indicator to where its unit now projects to.
  // has to run after the render queue is drained, not before it
  void UpdateUnitIndicators();

  void ScaleViewPorts();

  // give a viewport the clip planes and orbit distances that suit the globe.
  // a viewport made before there is a globe is set up against the size one
  // would be built at, and put right by ConfigureViewPortsForGlobe once the
  // real one exists
  void ConfigureViewPortForGlobe(ViewPortController* Controller);

  void ConfigureViewPortsForGlobe(GlobeGeneratedEvent Event);

  void CreateSceneNodeFromEvent(CreateSceneNodeEvent Event);

  void CreateEntityFromEvent(CreateOgreEntityEvent Event);

  // makes MeshName an Ogre mesh from its glTF file (see MeshAsset.h) the
  // first time it's asked for. false, reported, if the file won't load. a
  // name Ogre already has (the globe's, say) is left alone
  bool EnsureMeshLoaded(const std::string& MeshName);

  void SetEntPosFromEvent(SetEntPositionEvent Event);

  // every unit's positions move on a tick: see TickPositions
  void EndUnitTick(SimTickEndedEvent Event);

  void ScaleEntityFromEvent(ScaleEntityEvent Event);

  void RotateEntityToSurfaceNormal(RotateEntToSurfaceNormalEvent Event);

  void ChangeEntityMaterial(ChangeEntMaterialEvent Event);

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

  // pins each health bar in IndicatorSnapshot to the top of its unit's mesh,
  // where the unit is drawn this frame, and hands them to the indicator
  // controller
  void PinUnitIndicators();

  void UpdatePathPreview(UpdatePathPreviewEvent Event);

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

  RenderSystem(const RenderSystem&) = delete;
  RenderSystem& operator=(const RenderSystem&) = delete;

  EventQueue* RenderQueue;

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

  // records every claimed viewport's camera for TryGetCameraSnapshot. run by
  // RenderFrame once the frame is drawn, so the snapshots show the cameras as
  // the players last saw them. public for tests, which never call RenderFrame
  void PublishCameraSnapshots();

  // the overlay controller, for tests to read its model and call its
  // handlers directly rather than through the render queue
  OverlayController* GetOverlayController() { return OverlayControl; }

  // the camera of the viewport Device controls, as of the last
  // PublishCameraSnapshots. safe to call from any thread: this is how an
  // instance builds its cursor ray (CameraSnapshot::RayThrough) without a
  // round trip through the render queue. false if no viewport answers to
  // Device yet
  bool TryGetCameraSnapshot(const InputDevice* Device,
                            CameraSnapshot* Out) const;

  SDL_Window* GetSDLWindow();

  WindowDescription GetPrimaryWindowInformation();

  Ogre::SceneNode* CreateSceneNode(std::string Name);
  Ogre::SceneNode* GetSceneNodeFromName(std::string Name);

  Ogre::Entity* CreateEntity(std::string Name, std::string MeshName);

  // what the render side holds for Unit, or null. for tests and the render
  // thread only - like everything else here, not safe from another thread
  const UnitRenderObjects* GetUnitRenderObjects(entt::entity Unit) const;

  ViewPortController* GetPrimaryViewport();

  GlobeInterface* GetGlobeInterface() const { return GlobeInt; }

  // what the simulation is handed to reach the render side: this system's
  // render queue, and whichever globe GlobeInterface has published
  SimulationLinks LinksForSimulation();

  float GetDeltaTime();

  std::vector<float> GetRenderWindowDimensions();

  ViewPortController* FindViewPortFromDevice(InputDevice* Device);
};
