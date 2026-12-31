// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <memory>
#include <vector>

#include <entt/entt.hpp>
#include <optional>  // NOLINT(build/include_order)

#include "engine/core/CameraSnapshot.h"
#include "engine/core/EventQueue.h"
#include "input/InputTranslator.h"
#include "sim/InstanceInboxEvent.h"
#include "ui/InteractionWheel.h"
#include "engine/render/RenderSystem.h"
#include "sim/Biome.h"
#include "engine/ui/SelectionBox.h"

// what one frame of PlayerGeneralControl::Update found for its GameInstance
// to act on: the instance owns the cursor and is the one the main thread
// knows its viewport by. these used to be trigger events on a queue and bus
// of their own, dispatched on the same thread straight after
struct ControlFrame {
  // orbit the camera by the translator's relative motion
  bool OrbitCamera = false;
  // the cursor moved
  bool CursorMoved = false;
  // zoom by the translator's scroll wheel
  bool Zoom = false;
  // the biome under the cursor, or none over the sky or the UI
  std::optional<BiomeType> HoveredBiome;
};
// class responsible for general player control over the game world
// such as (but not limited to), rotating the view point
// checking hit points
class PlayerGeneralControl {
 public:
  PlayerGeneralControl(InputTranslator* Translator, EventQueue* Queue,
                       InteractionWheel* Wheel);
  InputTranslator* PlayerTranslator;

  EventQueue* ControlQueue;
  InteractionWheel* InteractionWheelToNotify;
  ControlFrame Update(float Dt);

  // the whole select gesture, from the verb going down to it coming back up.
  // a short one picks with a ray and a long one picks with a box, and this is
  // the only place that decides which - see DragSelectCommand
  void OnSelectDrag(DragSelectCommand Cmd);

  // the game was paused or left: a box being dragged or a move being
  // previewed is put away, not carried out
  void Interrupt();

  // the camera and globe the render side last drew for this player, from a
  // CameraFrameEvent on the instance's inbox. kept until the next one
  void OnCameraFrame(const CameraFrameEvent& Frame);

 private:
  // the rubber band on screen while a box is being dragged. owned here rather
  // than by the interaction wheel because it belongs to the gesture, and the
  // gesture is this class's business - the wheel only ever hears the result
  std::unique_ptr<SelectionBox> SelectionRectangle;

  // this player's camera as the render side last sent it. false before the
  // first CameraFrameEvent
  bool Camera(CameraSnapshot* Out) const;
  std::optional<CameraSnapshot> LatestCamera;
  // the globe that camera was drawn over, or null before there is one
  const Globe* LatestGlobe = nullptr;
  // where the player's UI showed in the latest frame, and whether the
  // select gesture under way began on it, so is the UI's and selects nothing
  std::vector<ScreenRect> LatestUiCover;
  bool GestureOnUi = false;

  // the ray from this player's camera through a point on their viewport,
  // built on this thread from that snapshot
  bool CursorRay(float ScreenX, float ScreenY, SimRay* Out) const;

  // finds the ground under the current cursor position, used every frame
  // while hold-to-preview is active - the select gesture only picks once, on
  // release, so it cant be the thing that keeps the preview fed. never picks
  // a unit: hovering over one mid-preview is not a click on it
  void TriggerPreviewRayTrace();

  // the ground under a point on the viewport. false if the camera or globe
  // isn't known yet, or the ray misses the globe
  bool GroundAt(float ScreenX, float ScreenY, GlobeRayHit* Out) const;

  // whether the player's UI covers a point on the viewport: a click there is
  // the UI's
  bool IsOverUi(float ScreenX, float ScreenY) const;

  // the biome of the ground under the cursor, if the cursor is on it
  std::optional<BiomeType> BiomeUnderCursor() const;

  // the click that picks where the road being placed ends, or the settlement
  // stands
  void ConfirmSpot(const ActionContext& Context);

  // the click half of a finished select gesture - one ray at where the cursor
  // came back up, sent to the simulation to pick with
  void TriggerSelectRayTrace(const ActionContext& Context, bool Additive);

  // the box half - the rectangle the gesture swept, sent to the simulation
  // with the camera it was swept with, to pick with
  void TriggerBoxSelect(const DragSelectCommand& Cmd);

  bool WasPreviewing = false;
};
