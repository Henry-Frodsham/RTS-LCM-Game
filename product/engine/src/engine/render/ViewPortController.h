// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <vector>

#include "engine/core/CameraSnapshot.h"
#include "engine/core/EventQueue.h"
#include "engine/input/InputDevice.h"
#include "engine/render/OrbitCamera.h"

// a rectangle of the window in pixels, from its top left corner
struct PixelRect {
  int Left = 0;
  int Top = 0;
  int Width = 0;
  int Height = 0;
};

// view port (camera) for each split screen instance: a share of the window,
// and the camera drawn into it. RenderSystem draws the scene with the
// camera's matrices, so what is drawn and what a cursor ray or a health bar
// is built from are the same numbers
class ViewPortController {
 private:
  InputDevice* ControllingDevice = nullptr;

  OrbitCamera Camera;

  // the share of the window, 0 to 1 across and down from its top left
  float RelativeLeft = 0.f;
  float RelativeTop = 0.f;
  float RelativeWidth = 1.f;
  float RelativeHeight = 1.f;

  // the window's size in pixels
  int WindowWidth = 0;
  int WindowHeight = 0;

  // what the camera orbits
  Vec3 OrbitPoint;

  int ControllingInstanceNumber = 0;
  int ViewerPlayerId = 0;

  // the inbox of the instance this viewport is drawn for, or null
  EventQueue* CameraInbox = nullptr;

 public:
  // change portion of the screen taken up by split screen
  void ChangeViewPortDimensions(float Left, float Top, float Width,
                                float Height);

  // the window this viewport is a share of has become this many pixels
  void SetWindowSize(int Width, int Height);

  // where the viewport is in the window, in whole pixels, each edge cut down
  // to a pixel as an Ogre viewport worked out its own
  PixelRect GetPixelRect() const;

  // the viewport's width over its height, in pixels. 1 for a viewport with
  // no size yet
  float Aspect() const;

  const OrbitCamera& GetCamera() const { return Camera; }
  // motion doesnt consider a 3d coordinate because the orbit is at a fixed
  // depth
  void MoveCameraOrbitingPoint2DMotion(Vec2 RelativeMotion,
                                       const Vec3& OrbitPoint);
  void MoveCameraDepth(float WheelDelta, const Vec3& OrbitPoint);
  // InstanceNumber is the split screen instance (its seat's local number)
  // this viewport belongs to, or 0 while it is still the unclaimed menu
  // viewport. it names the per player screen space UI drawn over it
  void RegisterControllingDevice(InputDevice* Device, int InstanceNumber = 0);

  int GetInstanceNumber() const { return ControllingInstanceNumber; }

  // the player id in the simulation of whoever this viewport is drawn for,
  // which the owner-aware shaders and the unit bars compare an object's owner
  // with. the instance number until the game starts and ids are given out
  void SetViewerPlayerId(int PlayerId) { ViewerPlayerId = PlayerId; }
  int GetViewerPlayerId() const { return ViewerPlayerId; }

  bool IsControllerByDevice(InputDevice* Device);

  // the device this viewport answers to, or nullptr while nobody has claimed
  // it
  const InputDevice* GetControllingDevice() const { return ControllingDevice; }

  // the camera as plain data, for building cursor rays off the render
  // thread. see WorldScene::PublishCameraSnapshots
  CameraSnapshot TakeCameraSnapshot() const;

  // where WorldScene::PublishCameraSnapshots sends this viewport's camera
  // each frame: the inbox of the instance it is drawn for. null sends it
  // nowhere
  void SendCameraTo(EventQueue* Inbox) { CameraInbox = Inbox; }
  EventQueue* GetCameraInbox() const { return CameraInbox; }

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

  ViewPortController(int WindowWidth, int WindowHeight);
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

  // Around is the point to orbit from here on
  void InitOrbitCamera(const Vec3& Around, float Distance);
  const Vec3& GetOrbitPoint() const { return OrbitPoint; }
  void SetOrbitDistanceLimits(float MinDistance, float MaxDistance);
  void ZoomOrbitingPoint(float Delta);
};
