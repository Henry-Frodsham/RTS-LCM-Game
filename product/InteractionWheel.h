// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "ECSHelper.h"
#include "InputTranslator.h"
#include "InteractionWheelCallbackCommands.h"
#include "RenderSystem.h"
#include "ShareInfoEvent.h"
#include "Tile.h"
#include "UnitSelection.h"
#include "UIEvent.h"
#include "Biome.h"
#include <entt/entt.hpp>

// the quick interaction wheel accessible through RT or right click
class InteractionWheel {
 public:
  InteractionWheel(InputTranslator* Device, int ThreadNum,
                   ECSHelper* Interactor, Player* Play);

  // runs this player's queued notifications, then mirrors any selection
  // results the simulation has posted for them
  void UpdateAndWarmupContext();

  // the id this player's units and commands carry in the simulation
  int PlayerId() const { return ThreadID; }

  void OnContextActionCommand(ContextActionCommand Cmd);

  void OnPressActionCommand(PressActionCommand Cmd);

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

  EventQueue* ForeignNotifQueue;
  ECSHelper* Factory;

  Player* GamePlayer;

 private:
  InputTranslator* DeviceState;

  EventBus* ForeignNotifBus;

  // every unit this player currently has selected, as the simulation last
  // reported it. a click picks one, a box drag picks as many as it encloses,
  // and holding the add-to-selection modifier makes either of those extend
  // the set rather than replace it
  UnitSelection Selection;

  Ogre::Vector3f Position;
  Ogre::Vector3f SurfaceNormal;

  BiomeType SelectedBiome;

  bool PreviewActive = false;
  uint32_t LastPreviewedTile = InvalidTileID;

  // a finished box drag, passed on to the simulation as a SelectUnitsCommand
  void ReceiveBoxSelectResult(NotifyBoxSelectResult Event);

  // the ground under the cursor while hold-to-preview is held
  void ReceiveRayResult(NotifyRayResult Event);

  // what the simulation made of one of this player's select commands: the
  // selection to mirror, and for a click on open ground, where it landed
  void ApplySelectionResult(SelectionResult Result);
  void CommitPathPreview(CommitPathPreviewEvent Event);
  void CallBackButtonA(CallBackACommand Cmd);
  void CallBackButtonB(CallBackBCommand Cmd);
  void CallBackButtonC(CallBackCCommand Cmd);
  void CallBackButtonD(CallBackDCommand Cmd);
  bool Visibility;

  // this player's number, which is also their id in the simulation: the
  // PlayerId their units are spawned with and their select commands carry
  int ThreadID;
};
