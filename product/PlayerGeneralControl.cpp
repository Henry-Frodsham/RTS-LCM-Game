// Copyright (c) 2025 Henry Frodsham
#include "PlayerGeneralControl.h"

#include <vector>

#include "OgreConversions.h"

// general player control, class controlling input translator events and
// transforming them into camera control and interactions
PlayerGeneralControl::PlayerGeneralControl(InputTranslator* Translator,
                                           EventQueue* Queue,
                                           InteractionWheel* Wheel)
    : PlayerTranslator(Translator),
      ControlQueue(Queue),
      InteractionWheelToNotify(Wheel) {
  TriggerBus = new EventBus();
  TriggerQueue = new EventQueue(TriggerBus);

  PlayerTranslator->ActionBus->Subscribe<DragSelectCommand>(std::bind(
      &PlayerGeneralControl::OnSelectDrag, this, std::placeholders::_1));
  TriggerBus->Subscribe<RayPickResult>(std::bind(
      &PlayerGeneralControl::OnCompletedTrace, this, std::placeholders::_1));
  TriggerBus->Subscribe<BoxPickResult>(std::bind(
      &PlayerGeneralControl::OnCompletedBoxSelect, this,
      std::placeholders::_1));

  SelectionRectangle = new SelectionBox(
      "selection_box", PlayerTranslator->ManagedDevice, "GREEN",
      PlayerTranslator->GetThreadNumber());
}

void PlayerGeneralControl::Update(float Dt) {
  // while a unit is selected, holding the orbit modifier (right mouse or
  // left trigger) drives the hold-to-preview move gesture instead of
  // orbiting the camera - orbiting only applies with nothing selected
  const bool Selected = InteractionWheelToNotify->HasSelection();
  const bool Holding = PlayerTranslator->HoldingRMBorLT();
  const bool Previewing = Selected && Holding;

  if (Previewing) {
    TriggerPreviewRayTrace();
  } else if (PlayerTranslator->HasRelativeMotion() && Holding) {
    TriggerQueue->Enqueue(CameraControlTrigger());
  }

  if (WasPreviewing && !Previewing) {
    // modifier released after a preview - commit whatever was last shown
    InteractionWheelToNotify->ForeignNotifQueue->Enqueue(
        CommitPathPreviewEvent());
  }
  InteractionWheelToNotify->SetPreviewActive(Previewing);
  WasPreviewing = Previewing;

  if (PlayerTranslator->HasRelativeMotion()) {
    TriggerQueue->Enqueue(RelativeMotionTrigger());
  }
  if (PlayerTranslator->GetPreciseMouseWheelY() != 0.f) {
    TriggerQueue->Enqueue(MouseWheelTrigger());
  }
  TriggerQueue->Dispatch();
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
      break;

    case DragPhase::Update:
      // only published once the gesture is a box (see
      // InputTranslator::UpdateSelectDrag), so reaching here is the band
      // earning its place on screen
      SelectionRectangle->SetCorners(Cmd.OriginX, Cmd.OriginY,
                                     Cmd.Context.MouseX, Cmd.Context.MouseY);
      SelectionRectangle->ChangeVisibility(true);
      break;

    case DragPhase::End:
      SelectionRectangle->ChangeVisibility(false);
      if (Cmd.ExceededThreshold) {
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
      break;
  }
}

bool PlayerGeneralControl::CursorRay(float ScreenX, float ScreenY,
                                     SimRay* Out) const {
  CameraSnapshot Camera;
  if (!RenderSystem::GetInstance().TryGetCameraSnapshot(
          PlayerTranslator->ManagedDevice, &Camera)) {
    return false;  // no viewport answers to this device yet
  }
  *Out = Camera.RayThrough(ScreenX, ScreenY);
  return true;
}

void PlayerGeneralControl::TriggerSelectRayTrace(const ActionContext& Context,
                                                 bool Additive) {
  SimRay Ray;
  if (!CursorRay(Context.MouseX, Context.MouseY, &Ray)) {
    return;
  }
  RenderSystem::GetInstance().RenderQueue->Enqueue(StartRayTraceEvent(
      Ray,
      [](EventQueue* queue, RayPickResult Event) { queue->Enqueue(Event); },
      TriggerQueue, Additive));
}

void PlayerGeneralControl::TriggerBoxSelect(const DragSelectCommand& Cmd) {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(StartBoxSelectEvent(
      std::vector<float>{Cmd.OriginX, Cmd.OriginY},
      std::vector<float>{Cmd.Context.MouseX, Cmd.Context.MouseY},
      PlayerTranslator->ManagedDevice, Cmd.Additive,
      [](EventQueue* queue, BoxPickResult Event) { queue->Enqueue(Event); },
      TriggerQueue));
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
  SimRay Ray;
  if (Cursor.size() < 2 || !CursorRay(Cursor[0], Cursor[1], &Ray)) {
    return;
  }

  // the same globe the simulation reads through SimulationLinks: published
  // by the render thread once it is built (which never runs alongside the
  // instances) and never changed after
  const Globe* World =
      RenderSystem::GetInstance().LinksForSimulation().CurrentGlobe();
  if (!World) {
    return;
  }

  const GlobeRayHit Hit = CastWorldRayAtGlobe(*World, Ray);
  if (Hit.DidHit) {
    InteractionWheelToNotify->ForeignNotifQueue->Enqueue(
        NotifyRayResult(ToOgre(Hit.HitPoint), ToOgre(Hit.SurfaceNormal),
                        Hit.HitBiome, Hit.TileID));
  }
}

// callback function from a click's completed raytrace in render system
void PlayerGeneralControl::OnCompletedTrace(RayPickResult Event) {
  if (Event.HasEntity()) {
    // the ground behind the entity travels with it. if the entity turns out
    // to be one this player cannot select, the click still has somewhere on
    // the map to turn towards - see InteractionWheel::FaceSelectionTowards
    InteractionWheelToNotify->ForeignNotifQueue->Enqueue(
        NotifyEntityResult(Event.HitEntity, Event.Additive,
                           ToOgre(Event.Terrain.HitPoint),
                           Event.Terrain.DidHit));
  } else if (Event.Terrain.DidHit) {
    InteractionWheelToNotify->ForeignNotifQueue->Enqueue(
        NotifyRayResult(ToOgre(Event.Terrain.HitPoint),
                        ToOgre(Event.Terrain.SurfaceNormal),
                        Event.Terrain.HitBiome, Event.Terrain.TileID));
  }
}

// callback function from a completed box select in render system. an empty
// box is still forwarded - a drag over open ground that selects nothing is
// how a player clears their selection, so it has to reach the wheel rather
// than being dropped here
void PlayerGeneralControl::OnCompletedBoxSelect(BoxPickResult Event) {
  InteractionWheelToNotify->ForeignNotifQueue->Enqueue(
      NotifyBoxSelectResult(Event.Entities, Event.Additive));
}
