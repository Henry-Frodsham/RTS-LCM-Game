// Copyright (c) 2025 Henry Frodsham
#include "instance/PlayerGeneralControl.h"

#include <algorithm>
#include <memory>
#include <vector>

#include "core/GameErrorManifest.h"
#include "engine/core/ErrorReporter.h"
#include "sim/GlobeRay.h"
#include "sim/WorldEvent.h"

// general player control, class controlling input translator events and
// transforming them into camera control and interactions
PlayerGeneralControl::PlayerGeneralControl(InputTranslator* Translator,
                                           EventQueue* Queue,
                                           InteractionWheel* Wheel)
    : PlayerTranslator(Translator),
      ControlQueue(Queue),
      InteractionWheelToNotify(Wheel),
      SelectionRectangle(std::make_unique<SelectionBox>(
          "selection_box", PlayerTranslator->ManagedDevice, "GREEN",
          PlayerTranslator->GetThreadNumber())) {}

ControlFrame PlayerGeneralControl::Update(float Dt) {
  ControlFrame Frame;

  // while a unit is selected, holding the orbit modifier (right mouse or
  // left trigger) drives the hold-to-preview move gesture instead of
  // orbiting the camera - orbiting only applies with nothing selected
  const bool Selected = InteractionWheelToNotify->HasSelection();
  const bool Holding = PlayerTranslator->HoldingRMBorLT();
  // a road or settlement being placed has the cursor and the clicks to itself
  const bool Previewing =
      Selected && Holding && !InteractionWheelToNotify->IsPlacing();

  // the wheel hears the gesture has started or ended before it hears what
  // the gesture found: a preview only counts ground found while it is
  // active, and a release commits after the preview is put away, as it did
  // when both went round a queue
  InteractionWheelToNotify->SetPreviewActive(Previewing);

  if (Previewing || InteractionWheelToNotify->IsPickingSpot()) {
    TriggerPreviewRayTrace();
  }
  if (!Previewing && PlayerTranslator->HasRelativeMotion() && Holding) {
    Frame.OrbitCamera = true;
  }

  if (WasPreviewing && !Previewing) {
    // modifier released after a preview - commit whatever was last shown
    InteractionWheelToNotify->CommitPathPreview();
  }
  WasPreviewing = Previewing;

  Frame.CursorMoved = PlayerTranslator->HasRelativeMotion();
  Frame.HoveredBiome = BiomeUnderCursor();
  Frame.Zoom = PlayerTranslator->GetPreciseMouseWheelY() != 0.f;
  return Frame;
}

// the one place a select gesture becomes a world query. a gesture that never
// travelled far enough to be a box picks with a ray at the point it ended,
// exactly as a click always did; one that did picks with the rectangle it
// swept. either way the world is only asked once, on the release - the press
// edge just opens the gesture
void PlayerGeneralControl::OnSelectDrag(DragSelectCommand Cmd) {
  switch (Cmd.Phase) {
    case DragPhase::Begin:
      // nothing on screen yet. a press that turns out to be a click should
      // never flash a zero sized rubber band
      GestureOnUi = IsOverUi(Cmd.Context.MouseX, Cmd.Context.MouseY);
      break;

    case DragPhase::Update:
      if (GestureOnUi || InteractionWheelToNotify->IsPlacing()) break;
      // only published once the gesture is a box (see
      // InputTranslator::UpdateSelectDrag), so reaching here is the band
      // earning its place on screen
      SelectionRectangle->SetCorners(Cmd.OriginX, Cmd.OriginY,
                                     Cmd.Context.MouseX, Cmd.Context.MouseY);
      SelectionRectangle->ChangeVisibility(true);
      break;

    case DragPhase::End:
      SelectionRectangle->ChangeVisibility(false);
      // a press on CONFIRM that the UI did not claim picks in the world too
      if (InteractionWheelToNotify->TakeRoadConfirmed() && !GestureOnUi) {
        ErrorReporter().Report(ErrorDetail::CreateError(
            GameErrorCode::ROAD_CONFIRM_CLICKED_THROUGH));
      }
      if (GestureOnUi) {
        GestureOnUi = false;
      } else if (InteractionWheelToNotify->IsPlacing()) {
        // nothing is selected while a road or settlement is placed, so the
        // city it is for can't change mid-way. a click picks its spot
        if (!Cmd.ExceededThreshold) {
          ConfirmSpot(Cmd.Context);
        }
      } else if (Cmd.ExceededThreshold) {
        TriggerBoxSelect(Cmd);
      } else {
        TriggerSelectRayTrace(Cmd.Context, Cmd.Additive);
      }
      break;

    case DragPhase::Cancel:
      // the gesture was taken away rather than completed, so the band comes
      // off screen and nothing is picked - the selection is left exactly as
      // the player last left it
      SelectionRectangle->ChangeVisibility(false);
      GestureOnUi = false;
      break;
  }
}

void PlayerGeneralControl::Interrupt() {
  SelectionRectangle->ChangeVisibility(false);
  InteractionWheelToNotify->SetPreviewActive(false);
  WasPreviewing = false;
}

void PlayerGeneralControl::OnCameraFrame(const CameraFrameEvent& Frame) {
  LatestCamera = Frame.Camera;
  LatestGlobe = Frame.World;
  LatestUiCover = Frame.UiCover;
}

bool PlayerGeneralControl::Camera(CameraSnapshot* Out) const {
  if (!LatestCamera) {
    return false;
  }
  *Out = *LatestCamera;
  return true;
}

bool PlayerGeneralControl::CursorRay(float ScreenX, float ScreenY,
                                     SimRay* Out) const {
  CameraSnapshot Snapshot;
  if (!Camera(&Snapshot)) {
    return false;  // no viewport answers to this device yet
  }
  *Out = Snapshot.RayThrough(ScreenX, ScreenY);
  return true;
}

// the click goes straight to the simulation as its ray, and the simulation
// works out what it hit and what that means for the selection (see
// SelectAtCursorCommand). it used to go to the render thread for an Ogre
// scene query, come back here, go on to the wheel, which read the registry to
// see whose unit it was, and then to the simulation for approval, which came
// back through a callback: a frame or more for each step
void PlayerGeneralControl::TriggerSelectRayTrace(const ActionContext& Context,
                                                 bool Additive) {
  CameraSnapshot Snapshot;
  if (!Camera(&Snapshot)) {
    return;  // no viewport answers to this device yet
  }
  // the camera goes too, so the simulation can tell a click on a banner
  InteractionWheelToNotify->Factory->LocalQueue->Enqueue(
      SelectAtCursorCommand(InteractionWheelToNotify->PlayerId(), Snapshot,
                            Context.MouseX, Context.MouseY, Additive));
}

// the box goes to the simulation the same way as the click, with the camera
// rather than a ray (see SelectInBoxCommand). it used to go to the render
// thread for an Ogre volume query, come back here through a callback, go on
// to the wheel and only then to the simulation
void PlayerGeneralControl::TriggerBoxSelect(const DragSelectCommand& Cmd) {
  CameraSnapshot Snapshot;
  if (!Camera(&Snapshot)) {
    return;
  }
  InteractionWheelToNotify->Factory->LocalQueue->Enqueue(SelectInBoxCommand(
      InteractionWheelToNotify->PlayerId(), Snapshot, Cmd.OriginX, Cmd.OriginY,
      Cmd.Context.MouseX, Cmd.Context.MouseY, Cmd.Additive));
}

// the preview only wants the ground under the cursor, which this thread can
// find for itself: the ray from its camera snapshot, cast against the globe.
// it used to go through the render queue as a full pick, a frame or more
// each way, and the answer was handled as a click - so sweeping the cursor
// over one of your own units mid-preview selected it instead, and over
// somebody else's turned the selection to face it
void PlayerGeneralControl::TriggerPreviewRayTrace() {
  const std::vector<float> Cursor =
      PlayerTranslator->GetNormalizedCursorPosition();
  GlobeRayHit Hit;
  if (Cursor.size() < 2 || !GroundAt(Cursor[0], Cursor[1], &Hit)) {
    return;
  }
  if (InteractionWheelToNotify->IsPickingSpot()) {
    // a spot behind the UI can't be clicked, so isn't offered
    if (!IsOverUi(Cursor[0], Cursor[1])) {
      InteractionWheelToNotify->PreviewSpot(Hit);
    }
  } else {
    InteractionWheelToNotify->PreviewGround(Hit);
  }
}

// the globe is the one the camera was drawn over, sent with it. never changed
// once built, so it can be read here
bool PlayerGeneralControl::GroundAt(float ScreenX, float ScreenY,
                                    GlobeRayHit* Out) const {
  SimRay Ray;
  if (!LatestGlobe || !CursorRay(ScreenX, ScreenY, &Ray)) {
    return false;
  }
  *Out = CastWorldRayAtGlobe(*LatestGlobe, Ray);
  return Out->DidHit;
}

bool PlayerGeneralControl::IsOverUi(float ScreenX, float ScreenY) const {
  return std::any_of(LatestUiCover.begin(), LatestUiCover.end(),
                     [ScreenX, ScreenY](const ScreenRect& Box) {
                       return Box.Contains(ScreenX, ScreenY);
                     });
}

std::optional<BiomeType> PlayerGeneralControl::BiomeUnderCursor() const {
  const std::vector<float> Cursor =
      PlayerTranslator->GetNormalizedCursorPosition();
  if (Cursor.size() < 2) {
    return std::nullopt;
  }
  GlobeRayHit Hit;
  if (IsOverUi(Cursor[0], Cursor[1]) || !GroundAt(Cursor[0], Cursor[1], &Hit)) {
    return std::nullopt;
  }
  return Hit.HitBiome;
}

void PlayerGeneralControl::ConfirmSpot(const ActionContext& Context) {
  GlobeRayHit Hit;
  if (GroundAt(Context.MouseX, Context.MouseY, &Hit)) {
    InteractionWheelToNotify->ConfirmSpot(Hit);
  }
}
