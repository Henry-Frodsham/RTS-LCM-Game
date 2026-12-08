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

  void UpdateAndWarmupContext();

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

  // every unit this player currently has selected. a click picks one, a box
  // drag picks as many as it encloses, and holding the add-to-selection
  // modifier makes either of those extend the set rather than replace it
  UnitSelection Selection;

  Ogre::Vector3f Position;
  Ogre::Vector3f SurfaceNormal;

  BiomeType SelectedBiome;

  bool PreviewActive = false;
  uint32_t LastPreviewedTile = InvalidTileID;

  void ShareInfoSelectedEntReceive(NotifyEntityResult Event);
  void SucessfulEntitySelection(SelectEntitySuccessEvent Event);
  void ReceiveBoxSelectResult(NotifyBoxSelectResult Event);
  void ReceiveRayResult(NotifyRayResult Event);

  // turns every selected unit to look at a world point. what a click that
  // did not land on a selectable unit now means, whether it hit open ground
  // or somebody else's unit - each unit is validated on its own by
  // ECSHelper::ValidateEntityFacing, so anything in the set that cannot turn
  // simply doesn't
  void FaceSelectionTowards(Ogre::Vector3f Point);
  void CommitPathPreview(CommitPathPreviewEvent Event);
  void CallBackButtonA(CallBackACommand Cmd);
  void CallBackButtonB(CallBackBCommand Cmd);
  void CallBackButtonC(CallBackCCommand Cmd);
  void CallBackButtonD(CallBackDCommand Cmd);
  bool Visibility;

  int ThreadID;
};
