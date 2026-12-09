// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "ActionCommand.h"
#include "ConfigEvent.h"
#include "Cursor.h"
#include "ECSHelper.h"
#include "ErrorReporter.h"
#include "EventBus.h"
#include "EventQueue.h"
#include "InputListener.h"
#include "InputTranslator.h"
#include "InteractionWheel.h"
#include "Player.h"
#include "PlayerGeneralControl.h"
#include "PlayerUI.h"

class GameInstance {
 public:
  GameInstance(ErrorReporter* ParentR, EventQueue* ParentQ, InputDevice* Device,
               InputTranslator* DeviceTranslator, InteractionWheel* UIWheel,
               PlayerUI* PlayerInterface, Player* InstancePlayer,
               int ThreadNumber);

  void Run(float DT);

  // the instance thread's one inbox. every other thread sends an instance
  // what it has for it here: raw input from InputListener, viewport resizes
  // and config reloads from the main thread, the wheel's button presses and
  // the camera (CameraFrameEvent) from the render thread, and selection
  // results and production from the world thread (InstanceInboxEvent.h).
  // Run dispatches it once a frame, first. anything already on the instance
  // thread calls the class it wants directly
  EventQueue* LocalQueue;

  InputDevice* InstanceDevice;

  int InstanceNumber;

 private:
  ErrorReporter* ParentReporter;

  // this is ok to access directly since only this instance will access the
  // translator
  InputTranslator* InstanceTranslator;
  // for non thread safe requests such as accessing RenderSystem
  // ensures all non thread safe commands from instances are read in serial and
  // not in parallel
  EventQueue* UpstreamQueue;

  // what LocalQueue's events are published on, on this instance's thread
  EventBus* LocalBus;

  Cursor* InstanceCursor;

  InteractionWheel* InstanceUIWheel;

  PlayerUI* PlayerUIOverlay;
  Player* GamePlayer;
  PlayerGeneralControl* PlayerControl;

  // hands an action the translator produced this frame to whoever acts on it
  void HandleAction(const InstanceAction& Action);

  // the camera orbit, cursor and zoom a frame of PlayerControl asked for
  void ApplyControlFrame(const ControlFrame& Frame);
};
