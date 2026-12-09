// Copyright (c) 2025 Henry Frodsham
#include "ViewPortController.h"

#include <algorithm>
#include <vector>

#include "OgreConversions.h"

// constructor
ViewPortController::ViewPortController(Ogre::Viewport* NewVP) {
  ViewPort = NewVP;
  ControllingDevice = nullptr;
}

void ViewPortController::setOverlaysEnabled(bool Val) {
  ViewPort->setOverlaysEnabled(Val);
}

void ViewPortController::RegisterControllingDevice(InputDevice* Device,
                                                   int InstanceNumber) {
  ControllingDevice = Device;
  ControllingInstanceNumber = InstanceNumber;
}

bool ViewPortController::IsControllerByDevice(InputDevice* Device) {
  return ControllingDevice == Device;
}

bool ViewPortController::Equals(Ogre::Viewport* OtherViewport) {
  return OtherViewport == ViewPort;
}

// adjust camera viewing angle
void ViewPortController::MoveCamera(float Pitch, float Yaw) {
  ViewPort->getCamera();
}

// change the size of a split screen portion
void ViewPortController::ChangeViewPortDimensions(float Left, float Top,
                                                  float Width, float Height) {
  ViewPort->setDimensions(Left, Top, Width, Height);
}

// set the mask used by the camera, controls visibility of meshes with certain
// masks
void ViewPortController::setVisibilityMask(Ogre::uint32 Mask) {}

// toggle whether a camera is automatically included in the renderOneFrame()
// function if untoggled then Update() needs to be called to render a viewPort
bool ViewPortController::ToggleAutomaticRendering(bool Val) { return false; }

// update a specific camera when its not included in renderOneFrame()
void ViewPortController::Update() {}

// clear the render queue of this viewPort (Ogres queue)
void ViewPortController::Clear() {}

// get the view angles of a specific camera
std::vector<float> ViewPortController::GetCameraAngle() {
  Ogre::Camera* OgreCamera = ViewPort->getCamera();
  const Ogre::Quaternion& Q = OgreCamera->getDerivedOrientation();

  std::vector<float> Angles = {Q.getPitch().valueRadians(),
                               Q.getYaw().valueRadians(),
                               Q.getRoll().valueRadians()};
  return Angles;
}

// the inverse of the matrix the camera draws with, so a ray built from the
// snapshot goes through the scene as it is drawn
CameraSnapshot ViewPortController::TakeCameraSnapshot() const {
  return SnapshotOf(Camera, Aspect());
}

CameraSnapshot ViewPortController::SnapshotOf(const OrbitCamera& Camera,
                                              float Aspect) {
  const Mat4 Inverse = Camera.ViewProjection(Aspect).Inverse();

  CameraSnapshot Snapshot;
  for (int Row = 0; Row < 4; ++Row) {
    for (int Column = 0; Column < 4; ++Column) {
      Snapshot.InverseViewProjection[Row][Column] = Inverse.M[Row][Column];
    }
  }
  Snapshot.Position = Camera.Position();
  return Snapshot;
}

Ogre::Ray ViewPortController::CameraRay(float ScreenX, float ScreenY) const {
  return ViewPort->getCamera()->getCameraToViewportRay(ScreenX, ScreenY);
}

// the four planes enclosing what the rectangle covers, left open ended at the
// far end so distance never silently drops a unit out of a box the player
// clearly drew around it. corners are normalised here rather than by the
// caller, so a drag in any direction works without every call site
// remembering to sort them
Ogre::PlaneBoundedVolume ViewPortController::GetWorldVolumeForRect(
    float Left, float Top, float Right, float Bottom) {
  Ogre::Camera* RectC = ViewPort->getCamera();
  return RectC->getCameraToViewportBoxVolume(
      std::min(Left, Right), std::min(Top, Bottom), std::max(Left, Right),
      std::max(Top, Bottom), false);
}

Ogre::Vector3 ViewPortController::GetCameraPosition() const {
  return ToOgre(Camera.Position());
}

// the inverse of CameraSnapshot::RayThrough - a point in the world turned
// back into the place on screen it appears at, so screen space UI can be
// pinned to something in the scene
bool ViewPortController::ProjectToViewport(const Ogre::Vector3& WorldPos,
                                           float* OutX, float* OutY) const {
  if (!OutX || !OutY) {
    return false;
  }

  // the camera looks down its own -Z, so anything at or behind z == 0 is
  // behind the viewer. this has to be caught before the projection: the
  // perspective divide flips the sign of a point behind the camera and lands
  // it back on screen, mirrored, looking perfectly valid
  const Vec3 EyeSpace = Camera.View().TransformPoint(ToSim(WorldPos));
  if (EyeSpace.z >= 0.f) {
    return false;
  }

  // TransformPoint does the perspective divide itself, so this is already
  // normalised device coordinates, -1 to 1 on both axes
  const Vec3 Ndc = Camera.Projection(Aspect()).TransformPoint(EyeSpace);
  if (Ndc.x < -1.f || Ndc.x > 1.f || Ndc.y < -1.f || Ndc.y > 1.f) {
    return false;
  }

  // ndc y climbs upwards, every screen space coordinate in the project falls
  // downwards, hence the flip rather than the same mapping on both axes
  *OutX = (Ndc.x * 0.5f) + 0.5f;
  *OutY = 0.5f - (Ndc.y * 0.5f);
  return true;
}

// get the dimensions of a specific split screen instance
std::vector<float> ViewPortController::GetViewPortDimensions() {
  return std::vector<float>{ViewPort->getLeft(), ViewPort->getTop(),
                            ViewPort->getWidth(), ViewPort->getHeight()};
}
std::vector<int> ViewPortController::GetActualDimensions() {
  return std::vector<int>{ViewPort->getActualWidth(),
                            ViewPort->getActualHeight()};
}

void ViewPortController::SetClipDistances(Ogre::Real NearDistance,
                                          Ogre::Real FarDistance) {
  Camera.SetClipDistances(NearDistance, FarDistance);
  ApplyCamera();
}

void ViewPortController::SetOrbitDistanceLimits(Ogre::Real MinDistance,
                                                Ogre::Real MaxDistance) {
  Camera.SetDistanceLimits(MinDistance, MaxDistance);
}

void ViewPortController::InitOrbitCamera(const Ogre::Vector3& OrbitPoint,
                                         Ogre::Real Distance) {
  Camera.Init(ToSim(OrbitPoint), Distance);
  ApplyCamera();
}

void ViewPortController::ZoomOrbitingPoint(Ogre::Real Delta) {
  Camera.Zoom(Delta);
}

void ViewPortController::MoveCameraOrbitingPoint2DMotion(
    Ogre::Vector2f RelativeMotion, Ogre::Vector3f OrbitPoint) {
  Camera.Orbit(RelativeMotion.x, RelativeMotion.y, ToSim(OrbitPoint));
  ApplyCamera();
}

void ViewPortController::MoveCameraDepth(float WheelDelta,
                                         Ogre::Vector3f OrbitPoint) {
  Camera.Dolly(WheelDelta, ToSim(OrbitPoint));
  ApplyCamera();
}

float ViewPortController::Aspect() const {
  if (ViewPort == nullptr || ViewPort->getActualHeight() <= 0) {
    return 1.f;
  }
  return static_cast<float>(ViewPort->getActualWidth()) /
         static_cast<float>(ViewPort->getActualHeight());
}

void ViewPortController::ApplyCamera() {
  if (ViewPort == nullptr) {
    return;
  }
  Ogre::Camera* OgreCamera = ViewPort->getCamera();

  // the node still carries the camera, for anything Ogre works out from
  // where the camera is (sorting what it draws, say)
  const Quat Q = Camera.Orientation();
  Ogre::SceneNode* Node = OgreCamera->getParentSceneNode();
  Node->setOrientation(Ogre::Quaternion(Q.w, Q.x, Q.y, Q.z));
  Node->setPosition(ToOgre(Camera.Position()));
  OgreCamera->setNearClipDistance(Camera.NearClip());
  OgreCamera->setFarClipDistance(Camera.FarClip());

  // both laid out row by row, as Ogre's matrices are
  const Mat4 View = Camera.View();
  const Mat4 Projection = Camera.Projection(Aspect());
  OgreCamera->setCustomViewMatrix(
      true, Ogre::Affine3(Ogre::Matrix4(&View.M[0][0])));
  OgreCamera->setCustomProjectionMatrix(true,
                                        Ogre::Matrix4(&Projection.M[0][0]));
}
