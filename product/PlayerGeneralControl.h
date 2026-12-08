// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <entt/entt.hpp>

#include "EventQueue.h"
#include "InputTranslator.h"
#include "InteractionWheel.h"
#include "RenderSystem.h"
#include "SelectionBox.h"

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

 private:
  // the rubber band on screen while a box is being dragged. owned here rather
  // than by the interaction wheel because it belongs to the gesture, and the
  // gesture is this class's business - the wheel only ever hears the result
  SelectionBox* SelectionRectangle;

  // this player's camera as RenderSystem last published it. false before a
  // viewport answers to this player's device
  bool Camera(CameraSnapshot* Out) const;

  // the ray from this player's camera through a point on their viewport,
  // built on this thread from that snapshot
  bool CursorRay(float ScreenX, float ScreenY, SimRay* Out) const;

  // finds the ground under the current cursor position, used every frame
  // while hold-to-preview is active - the select gesture only picks once, on
  // release, so it cant be the thing that keeps the preview fed. never picks
  // a unit: hovering over one mid-preview is not a click on it
  void TriggerPreviewRayTrace();

  // the click half of a finished select gesture - one ray at where the cursor
  // came back up, sent to the simulation to pick with
  void TriggerSelectRayTrace(const ActionContext& Context, bool Additive);

  // the box half - the rectangle the gesture swept, sent to the simulation
  // with the camera it was swept with, to pick with
  void TriggerBoxSelect(const DragSelectCommand& Cmd);

  bool WasPreviewing = false;
};
