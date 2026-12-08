// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "ECSHelper.h"
#include "InputTranslator.h"
#include "InteractionWheelCallbackCommands.h"
#include "RenderSystem.h"
#include "Tile.h"
#include "UnitSelection.h"
#include "UIEvent.h"
#include "Biome.h"
#include "Globe.h"
#include <entt/entt.hpp>

// the quick interaction wheel accessible through RT or right click
class InteractionWheel {
 public:
  InteractionWheel(InputTranslator* Device, int ThreadNum,
                   ECSHelper* Interactor, Player* Play);

  // subscribes the wheel's button presses on the instance's bus, and keeps
  // the inbox they are sent to. the buttons are pressed on the render thread
  // (OverlayController), so a press reaches the wheel through the instance's
  // one inbox like anything else from another thread. until this is called
  // the wheel's buttons do nothing
  void Listen(EventBus& InstanceBus, EventQueue* Inbox);

  // mirrors any selection results the simulation has posted for this player
  // since the last call
  void TakeSelectionResults();

  // the id this player's units and commands carry in the simulation
  int PlayerId() const { return ThreadID; }

  void OnContextActionCommand(ContextActionCommand Cmd);

  // BACK (Q on a keyboard, B on a pad) is the only thing that empties the
  // selection now. clicking away from your units used to do it, which made
  // every misjudged click on the terrain throw the group away - and that
  // click is an order to face now, so it could not keep doing both
  void OnBackActionCommand(BackActionCommand Cmd);

  bool HasSelection() const { return !Selection.IsEmpty(); }

  // called every frame by PlayerGeneralControl - true while the hold-to-
  // preview gesture (right click / left trigger + a selected unit) is
  // active. going false hides the preview line and forgets the last
  // hovered tile, whether that's from a release or a deselection
  void SetPreviewActive(bool Active);

  // the ground under the cursor while hold-to-preview is held, found by
  // PlayerGeneralControl on this thread from its camera snapshot. a click or
  // a box drag doesn't come this way: each goes to the simulation as a
  // command (SelectAtCursorCommand, SelectInBoxCommand)
  void PreviewGround(const GlobeRayHit& Hit);

  // the hold-to-preview modifier was let go of: send the selection to the
  // ground the gesture last found, if it found any
  void CommitPathPreview();

  ECSHelper* Factory;

  Player* GamePlayer;

 private:
  InputTranslator* DeviceState;

  // the instance's inbox, where the wheel's buttons send their presses. null
  // until Listen
  EventQueue* ButtonInbox = nullptr;

  // every unit this player currently has selected, as the simulation last
  // reported it. a click picks one, a box drag picks as many as it encloses,
  // and holding the add-to-selection modifier makes either of those extend
  // the set rather than replace it
  UnitSelection Selection;

  // the ground last found under the cursor: by a click on open ground, or
  // by the hold-to-preview gesture. only meaningful once HasGround is set -
  // Ogre's vectors start out holding whatever was in memory, so they are
  // given values here rather than tested for NaN
  Ogre::Vector3f Position = Ogre::Vector3f::ZERO;
  Ogre::Vector3f SurfaceNormal = Ogre::Vector3f::UNIT_Y;
  BiomeType SelectedBiome = BiomeType::Ocean;
  bool HasGround = false;

  // whether the current preview gesture has found any ground. a release
  // only commits a move if it has: one held entirely over space would
  // otherwise send the selection to wherever the ground was last clicked
  bool PreviewHasTarget = false;

  bool PreviewActive = false;
  uint32_t LastPreviewedTile = InvalidTileID;

  // what the simulation made of one of this player's select commands: the
  // selection to mirror, and for a click on open ground, where it landed
  void ApplySelectionResult(SelectionResult Result);
  void CallBackButtonA(CallBackACommand Cmd);
  void CallBackButtonB(CallBackBCommand Cmd);
  void CallBackButtonC(CallBackCCommand Cmd);
  void CallBackButtonD(CallBackDCommand Cmd);
  bool Visibility;

  // this player's number, which is also their id in the simulation: the
  // PlayerId their units are spawned with and their select commands carry
  int ThreadID;
};
