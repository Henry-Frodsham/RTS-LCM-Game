// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <OGRE/Ogre.h>
#include <OGRE/OgrePrerequisites.h>

#include <vector>

#include "CursorRay.h"
#include "InputDevice.h"
#include "OrbitCamera.h"

// view port (camera) for each split screen instance
class ViewPortController {
 private:
  Ogre::Viewport* ViewPort;
  InputDevice* ControllingDevice;

  // the camera itself. the Ogre camera is handed its matrices (see
  // ApplyCamera) rather than working them out, so what is drawn and what a
  // cursor ray or a health bar is built from are the same numbers
  OrbitCamera Camera;

  // the viewport's width over its height, in pixels, as Ogre's automatic
  // aspect ratio worked it out. 1 for a viewport with no size yet
  float Aspect() const;

  int ControllingInstanceNumber = 0;
 public:
  bool ToggleAutomaticRendering(bool Val);

  void setOverlaysEnabled(bool Val);

  // determines which objects will be rendered on the screen
  void setVisibilityMask(Ogre::uint32 mask);

  // change camera angle
  void MoveCamera(float Pitch, float Yaw);

  // change portion of the screen taken up by split screen
  void ChangeViewPortDimensions(float Left, float Top, float Width,
                                float Height);

  // only required when viewport is set to not automatically update in the main
  // render loop
  void Update();

  // hands the camera to Ogre: its node's position and orientation, and the
  // view and projection matrices. called whenever the camera moves, and by
  // RenderSystem before every frame, since a resized window changes the
  // aspect ratio without the camera moving
  void ApplyCamera();

  const OrbitCamera& GetCamera() const { return Camera; }

  // destroys the frame buffer
  void Clear();

  // comparison with another viewport without allowing direct access to the
  // viewport
  bool Equals(Ogre::Viewport* OtherViewport);
  // motion doesnt consider a 3d coordinate because the orbit is at a fixed
  // depth
  void MoveCameraOrbitingPoint2DMotion(Ogre::Vector2f RelativeMotion,
                                       Ogre::Vector3f OrbitPoint);
  void MoveCameraDepth(float WheelDelta, Ogre::Vector3f OrbitPoint);
  // InstanceNumber is the split screen instance (and player id) this viewport
  // belongs to, or 0 while it is still the unclaimed menu viewport. anything
  // drawing per-player screen space UI over this viewport needs it to name
  // its overlay, because ViewPortUpdateListener::preViewportUpdate reads the
  // player id off the last character of an overlay's name
  void RegisterControllingDevice(InputDevice* Device, int InstanceNumber = 0);

  int GetInstanceNumber() const { return ControllingInstanceNumber; }

  bool IsControllerByDevice(InputDevice* Device);

  // the device this viewport answers to, or nullptr while nobody has claimed
  // it
  const InputDevice* GetControllingDevice() const { return ControllingDevice; }

  // the camera as plain data, for building cursor rays off the render
  // thread. see RenderSystem::PublishCameraSnapshots
  CameraSnapshot TakeCameraSnapshot() const;

  // the snapshot of Camera drawn Aspect (width over height) wide
  static CameraSnapshot SnapshotOf(const OrbitCamera& Camera, float Aspect);

  // the Ogre camera's own ray through a point on the viewport. for the render
  // thread and tests: anywhere else builds it from a snapshot
  Ogre::Ray CameraRay(float ScreenX, float ScreenY) const;

  // the Ogre camera's own volume behind a rectangle on the viewport, which
  // CameraSnapshot::BoxVolume builds the same way. for tests: a box drag is
  // answered by the simulation from a snapshot
  Ogre::PlaneBoundedVolume GetWorldVolumeForRect(float Left, float Top,
                                                 float Right, float Bottom);

  // where the camera is in world space. needed by anything that has to work
  // out what this viewport can actually see, e.g. rejecting a box select hit
  // sitting on the far side of the globe
  Ogre::Vector3 GetCameraPosition() const;

  // world space to this viewport's normalised 0-1 screen space, the same
  // coordinates ActionContext::MouseX/Y and every overlay element use.
  // returns false when the point has no place on screen at all - behind the
  // camera, or outside the frustum - in which case the outputs are untouched
  bool ProjectToViewport(const Ogre::Vector3& WorldPos, float* OutX,
                         float* OutY) const;
  // Copy constructor - required for vector storage
  ViewPortController(const ViewPortController&) = default;
  // Move constructor
  ViewPortController(ViewPortController&&) noexcept = default;

  explicit ViewPortController(Ogre::Viewport* NewVP);
  ~ViewPortController() {}

  std::vector<float> GetCameraAngle();
  std::vector<float> GetViewPortDimensions();
  std::vector<int> GetActualDimensions();

  // the near and far planes are a fraction of whatever the camera is looking
  // at, so they are set from outside rather than fixed at construction - a
  // camera made before the globe was built has to be told again afterwards
  void SetClipDistances(Ogre::Real NearDistance, Ogre::Real FarDistance);

  void InitOrbitCamera(const Ogre::Vector3& OrbitPoint, Ogre::Real Distance);
  void SetOrbitDistanceLimits(Ogre::Real MinDistance, Ogre::Real MaxDistance);
  void ZoomOrbitingPoint(Ogre::Real Delta);
};
