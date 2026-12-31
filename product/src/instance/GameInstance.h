// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <memory>

#include "input/ActionCommand.h"
#include "engine/core/ConfigEvent.h"
#include "input/Cursor.h"
#include "sim/ECSHelper.h"
#include "engine/core/ErrorReporter.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/input/InputListener.h"
#include "input/InputTranslator.h"
#include "ui/InteractionWheel.h"
#include "instance/Player.h"
#include "instance/PlayerGeneralControl.h"
#include "ui/PlayerUI.h"

// the game is starting, and this is the player id the instance plays as in
// the simulation (PlayerNumbering.h). on its inbox, from the main thread
struct AssignPlayerIdEvent {
  int PlayerId;
};

// whether this instance's player is in the game, rather than on a menu or
// paused. on its inbox, from the main thread
struct GameplayActiveEvent {
  bool Active;
};

// the game has been left for the menu: the instance forgets everything its
// player had in it - money, the wheel, the open windows - and is as it was
// when it was first made: out of the game, and on its own instance number
// until the next game gives a player id out. on its inbox, from the main
// thread
struct ClearPlayerEvent {};

class GameInstance {
 public:
  // the instance owns its player and everything built for it. Device is the
  // seat's, which outlives it
  GameInstance(ErrorReporter* ParentR, EventQueue* ParentQ, InputDevice* Device,
               std::unique_ptr<Player> InstancePlayer,
               std::unique_ptr<InputTranslator> DeviceTranslator,
               std::unique_ptr<InteractionWheel> UIWheel,
               std::unique_ptr<PlayerUI> PlayerInterface, int ThreadNumber);

  void Run(float DT);

  InputDevice* InstanceDevice;

  int InstanceNumber;

 private:
  ErrorReporter* ParentReporter;
  // for non thread safe requests such as accessing RenderSystem
  // ensures all non thread safe commands from instances are read in serial and
  // not in parallel
  EventQueue* UpstreamQueue;

  // in the order they depend on each other, so each is destroyed before
  // what it points at
  std::unique_ptr<Player> GamePlayer;
  // only this instance's thread touches the translator
  std::unique_ptr<InputTranslator> InstanceTranslator;
  // what LocalQueue's events are published on, on this instance's thread
  std::unique_ptr<EventBus> LocalBus;

 public:
  // the instance thread's one inbox. every other thread sends an instance
  // what it has for it here: raw input from InputListener, viewport resizes
  // and config reloads from the main thread, the wheel's button presses and
  // the camera (CameraFrameEvent) from the render side, and selection
  // results and production from the world thread (InstanceInboxEvent.h).
  // Run dispatches it once a frame, first. anything already on the instance
  // thread calls the class it wants directly
  std::unique_ptr<EventQueue> LocalQueue;

 private:
  std::unique_ptr<InteractionWheel> InstanceUIWheel;
  std::unique_ptr<PlayerUI> PlayerUIOverlay;
  std::unique_ptr<Cursor> InstanceCursor;
  std::unique_ptr<PlayerGeneralControl> PlayerControl;

  // hands an action the translator produced this frame to whoever acts on it
  void HandleAction(const InstanceAction& Action);

  // off, the world is out of the player's reach: only the cursor and the
  // pause button still work, for the menus. off until the game starts
  bool GameplayActive = false;
  void SetGameplayActive(bool Active);

  // the camera orbit, cursor and zoom a frame of PlayerControl asked for
  void ApplyControlFrame(const ControlFrame& Frame);
};
