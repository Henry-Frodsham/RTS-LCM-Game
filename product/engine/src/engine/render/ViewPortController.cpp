// Copyright (c) 2025 Henry Frodsham
#include "engine/render/ViewPortController.h"

#include <algorithm>
#include <vector>

ViewPortController::ViewPortController(int WindowWidth, int WindowHeight)
    : WindowWidth(WindowWidth), WindowHeight(WindowHeight) {}

void ViewPortController::RegisterControllingDevice(InputDevice* Device,
                                                   int InstanceNumber) {
  ControllingDevice = Device;
  ControllingInstanceNumber = InstanceNumber;
  ViewerPlayerId = InstanceNumber;
}

bool ViewPortController::IsControllerByDevice(InputDevice* Device) {
  return ControllingDevice == Device;
}

// change the size of a split screen portion
void ViewPortController::ChangeViewPortDimensions(float Left, float Top,
                                                  float Width, float Height) {
  RelativeLeft = Left;
  RelativeTop = Top;
  RelativeWidth = Width;
  RelativeHeight = Height;
}

void ViewPortController::SetWindowSize(int Width, int Height) {
  WindowWidth = Width;
  WindowHeight = Height;
}

PixelRect ViewPortController::GetPixelRect() const {
  const float W = static_cast<float>(WindowWidth);
  const float H = static_cast<float>(WindowHeight);
  return {static_cast<int>(RelativeLeft * W), static_cast<int>(RelativeTop * H),
          static_cast<int>(RelativeWidth * W),
          static_cast<int>(RelativeHeight * H)};
}

std::vector<float> ViewPortController::GetCameraAngle() {
  return {Camera.Pitch(), Camera.Yaw(), 0.f};
}

// the inverse of the matrix the camera draws with, so a ray built from the
// snapshot goes through the scene as it is drawn
CameraSnapshot ViewPortController::TakeCameraSnapshot() const {
  return SnapshotOf(Camera, Aspect());
}

CameraSnapshot ViewPortController::SnapshotOf(const OrbitCamera& Camera,
                                              float Aspect) {
  const Mat4 Forward = Camera.ViewProjection(Aspect);
  const Mat4 Inverse = Forward.Inverse();

  CameraSnapshot Snapshot;
  for (int Row = 0; Row < 4; ++Row) {
    for (int Column = 0; Column < 4; ++Column) {
      Snapshot.InverseViewProjection[Row][Column] = Inverse.M[Row][Column];
      Snapshot.ViewProjection[Row][Column] = Forward.M[Row][Column];
    }
  }
  Snapshot.Aspect = Aspect;
  Snapshot.Position = Camera.Position();
  return Snapshot;
}

Vec3 ViewPortController::GetCameraPosition() const {
  return Camera.Position();
}

// the inverse of CameraSnapshot::RayThrough - a point in the world turned
// back into the place on screen it appears at, so screen space UI can be
// pinned to something in the scene
bool ViewPortController::ProjectToViewport(const Vec3& WorldPos, float* OutX,
                                           float* OutY) const {
  if (!OutX || !OutY) {
    return false;
  }

  // the camera looks down its own -Z, so anything at or behind z == 0 is
  // behind the viewer. this has to be caught before the projection: the
  // perspective divide flips the sign of a point behind the camera and lands
  // it back on screen, mirrored, looking perfectly valid
  const Vec3 EyeSpace = Camera.View().TransformPoint(WorldPos);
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
  return std::vector<float>{RelativeLeft, RelativeTop, RelativeWidth,
                            RelativeHeight};
}
std::vector<int> ViewPortController::GetActualDimensions() {
  const PixelRect Rect = GetPixelRect();
  return std::vector<int>{Rect.Width, Rect.Height};
}

void ViewPortController::SetClipDistances(float NearDistance,
                                          float FarDistance) {
  Camera.SetClipDistances(NearDistance, FarDistance);
}

void ViewPortController::SetOrbitDistanceLimits(float MinDistance,
                                                float MaxDistance) {
  Camera.SetDistanceLimits(MinDistance, MaxDistance);
}

void ViewPortController::InitOrbitCamera(const Vec3& Around,
                                         float Distance) {
  OrbitPoint = Around;
  Camera.Init(Around, Distance);
}

void ViewPortController::ZoomOrbitingPoint(float Delta) {
  Camera.Zoom(Delta);
}

void ViewPortController::MoveCameraOrbitingPoint2DMotion(
    Vec2 RelativeMotion, const Vec3& OrbitPoint) {
  Camera.Orbit(RelativeMotion.x, RelativeMotion.y, OrbitPoint);
}

void ViewPortController::MoveCameraDepth(float WheelDelta,
                                         const Vec3& OrbitPoint) {
  Camera.Dolly(WheelDelta, OrbitPoint);
}

float ViewPortController::Aspect() const {
  const PixelRect Rect = GetPixelRect();
  if (Rect.Height <= 0) {
    return 1.f;
  }
  return static_cast<float>(Rect.Width) / static_cast<float>(Rect.Height);
}
