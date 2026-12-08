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
  Ogre::Camera* Camera = ViewPort->getCamera();
  const Ogre::Quaternion& Q = Camera->getDerivedOrientation();

  std::vector<float> Angles = {Q.getPitch().valueRadians(),
                               Q.getYaw().valueRadians(),
                               Q.getRoll().valueRadians()};
  return Angles;
}

// the same matrix Ogre::Camera::getCameraToViewportRay inverts, so a ray
// built from the snapshot is the one the camera itself would have built
CameraSnapshot ViewPortController::TakeCameraSnapshot() const {
  const Ogre::Camera* Camera = ViewPort->getCamera();
  const Ogre::Matrix4 Inverse =
      (Camera->getProjectionMatrix() * Camera->getViewMatrix(true)).inverse();

  CameraSnapshot Snapshot;
  for (int Row = 0; Row < 4; ++Row) {
    for (int Column = 0; Column < 4; ++Column) {
      Snapshot.InverseViewProjection[Row][Column] = Inverse[Row][Column];
    }
  }
  Snapshot.Position = ToSim(Camera->getDerivedPosition());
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
  return ViewPort->getCamera()->getDerivedPosition();
}

// the inverse of CameraSnapshot::RayThrough - a point in the world turned
// back into the place on screen it appears at, so screen space UI can be
// pinned to something in the scene
bool ViewPortController::ProjectToViewport(const Ogre::Vector3& WorldPos,
                                           float* OutX, float* OutY) const {
  if (!OutX || !OutY) {
    return false;
  }

  Ogre::Camera* ProjC = ViewPort->getCamera();

  // an ogre camera looks down its own -Z, so anything at or behind z == 0 is
  // behind the viewer. this has to be caught before the projection: the
  // perspective divide flips the sign of a point behind the camera and lands
  // it back on screen, mirrored, looking perfectly valid
  const Ogre::Vector3 EyeSpace = ProjC->getViewMatrix(true) * WorldPos;
  if (EyeSpace.z >= 0.f) {
    return false;
  }

  // Matrix4 * Vector3 does the perspective divide itself, so this is already
  // normalised device coordinates, -1 to 1 on both axes
  const Ogre::Vector3 Ndc = ProjC->getProjectionMatrix() * EyeSpace;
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
  Ogre::Camera* Camera = ViewPort->getCamera();
  Camera->setNearClipDistance(NearDistance);
  Camera->setFarClipDistance(FarDistance);
}

void ViewPortController::SetOrbitDistanceLimits(Ogre::Real MinDistance,
                                                Ogre::Real MaxDistance) {
  mMinOrbitDistance = MinDistance;
  mMaxOrbitDistance = MaxDistance;
}

void ViewPortController::InitOrbitCamera(const Ogre::Vector3& OrbitPoint,
                                         Ogre::Real Distance) {
  mOrbitYawRad = 0.f;
  mOrbitPitchRad = 0.f;
  mOrbitDistance =
      Ogre::Math::Clamp(Distance, mMinOrbitDistance, mMaxOrbitDistance);

  Ogre::SceneNode* CamNode = ViewPort->getCamera()->getParentSceneNode();
  CamNode->setOrientation(Ogre::Quaternion::IDENTITY);
  CamNode->setPosition(OrbitPoint + Ogre::Vector3(0, 0, mOrbitDistance));
}

void ViewPortController::ZoomOrbitingPoint(Ogre::Real Delta) {
  mOrbitDistance = Ogre::Math::Clamp(mOrbitDistance + Delta, mMinOrbitDistance,
                                     mMaxOrbitDistance);
}

void ViewPortController::MoveCameraOrbitingPoint2DMotion(
    Ogre::Vector2f RelativeMotion, Ogre::Vector3f OrbitPoint) {
  constexpr Ogre::Real kPitchLimitRad = 1.53589f;  // ~88 degrees

  mOrbitYawRad -= RelativeMotion.x;
  mOrbitPitchRad -= RelativeMotion.y;
  mOrbitPitchRad =
      Ogre::Math::Clamp(mOrbitPitchRad, -kPitchLimitRad, kPitchLimitRad);

  Ogre::Camera* Camera = ViewPort->getCamera();
  Ogre::SceneNode* CamNode = Camera->getParentSceneNode();

  const Ogre::Quaternion YawRot(Ogre::Radian(mOrbitYawRad),
                                Ogre::Vector3::UNIT_Y);
  const Ogre::Quaternion PitchRot(Ogre::Radian(mOrbitPitchRad),
                                  Ogre::Vector3::UNIT_X);
  const Ogre::Quaternion Orientation = YawRot * PitchRot;

  CamNode->setOrientation(Orientation);
  CamNode->setPosition(OrbitPoint +
                       Orientation * Ogre::Vector3(0, 0, mOrbitDistance));
}
void ViewPortController::MoveCameraDepth(float WheelDelta,
                                         Ogre::Vector3f OrbitPoint) {
  // scaled off the actual orbit range (itself derived from the globe's
  // radius, see RenderSystem::CreateViewPort) rather than a flat literal, so
  // a wheel notch feels the same fraction of the zoom range on any planet
  // size instead of being tuned only for a unit-radius globe
  constexpr Ogre::Real kZoomSensitivityFraction = 0.1f;
  const Ogre::Real ZoomSensitivity =
      (mMaxOrbitDistance - mMinOrbitDistance) * kZoomSensitivityFraction;

  Ogre::Real Delta = -static_cast<Ogre::Real>(WheelDelta) * ZoomSensitivity;
  ZoomOrbitingPoint(Delta);

  Ogre::Camera* Camera = ViewPort->getCamera();
  Ogre::SceneNode* CamNode = Camera->getParentSceneNode();

  const Ogre::Quaternion Orientation = CamNode->getOrientation();
  CamNode->setPosition(OrbitPoint +
                       Orientation * Ogre::Vector3(0, 0, mOrbitDistance));
}