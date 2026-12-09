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
  void setOverlaysEnabled(bool Val);

  // change portion of the screen taken up by split screen
  void ChangeViewPortDimensions(float Left, float Top, float Width,
                                float Height);

  // hands the camera to Ogre: its node's position and orientation, and the
  // view and projection matrices. called whenever the camera moves, and by
  // RenderSystem before every frame, since a resized window changes the
  // aspect ratio without the camera moving
  void ApplyCamera();

  const OrbitCamera& GetCamera() const { return Camera; }

  // comparison with another viewport without allowing direct access to the
  // viewport
  bool Equals(Ogre::Viewport* OtherViewport);
  // motion doesnt consider a 3d coordinate because the orbit is at a fixed
  // depth
  void MoveCameraOrbitingPoint2DMotion(Vec2 RelativeMotion,
                                       const Vec3& OrbitPoint);
  void MoveCameraDepth(float WheelDelta, const Vec3& OrbitPoint);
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

  // where the camera is in world space. needed by anything that has to work
  // out what this viewport can actually see, e.g. rejecting a box select hit
  // sitting on the far side of the globe
  Vec3 GetCameraPosition() const;

  // world space to this viewport's normalised 0-1 screen space, the same
  // coordinates ActionContext::MouseX/Y and every overlay element use.
  // returns false when the point has no place on screen at all - behind the
  // camera, or outside the frustum - in which case the outputs are untouched
  bool ProjectToViewport(const Vec3& WorldPos, float* OutX,
                         float* OutY) const;
  // Copy constructor - required for vector storage
  ViewPortController(const ViewPortController&) = default;
  // Move constructor
  ViewPortController(ViewPortController&&) noexcept = default;

  explicit ViewPortController(Ogre::Viewport* NewVP);
  ~ViewPortController() {}

  // the camera's pitch and yaw about the point it orbits, then a roll it
  // never has
  std::vector<float> GetCameraAngle();
  std::vector<float> GetViewPortDimensions();
  std::vector<int> GetActualDimensions();

  // the near and far planes are a fraction of whatever the camera is looking
  // at, so they are set from outside rather than fixed at construction - a
  // camera made before the globe was built has to be told again afterwards
  void SetClipDistances(float NearDistance, float FarDistance);

  void InitOrbitCamera(const Vec3& OrbitPoint, float Distance);
  void SetOrbitDistanceLimits(float MinDistance, float MaxDistance);
  void ZoomOrbitingPoint(float Delta);
};
