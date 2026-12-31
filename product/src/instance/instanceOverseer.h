// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <BS_thread_pool.hpp>
#include <memory>  // NOLINT(build/include_order)
#include <optional>  // NOLINT(build/include_order)
#include <unordered_map>  // NOLINT(build/include_order)
#include <vector>  // NOLINT(build/include_order)

#include "engine/core/ConfigEvent.h"
#include "sim/ECSHelper.h"
#include "engine/core/ErrorReporter.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "instance/GameInstance.h"
#include "engine/input/InputListener.h"
#include "input/InputTranslator.h"
#include "instance/InstanceEvent.h"
#include "ui/InteractionWheel.h"
#include "ui/PlayerUI.h"
#include "engine/render/RenderSystem.h"
#include "engine/render/ResizeEvent.h"
#include "engine/render/ViewPortController.h"

// the class that "holds the reigns" over all instances

class InstanceOverseer {
 public:
  // the overseer runs on the main thread, so it has no inbox of its own. what
  // the instances send up arrives in the main thread's one inbox, AppInbox,
  // and is handled by what the overseer subscribes on AppBus
  // the instances run on Workers, the pool the app runs the simulation on
  InstanceOverseer(InputListener* ParentListener, ECSHelper* Interactor,
                   EventBus* AppBus, EventQueue* AppInbox,
                   BS::thread_pool<>* Workers);
  void ReviseAndUpdate(float DeltaTime);

  // hand a config reload down to every instance, on their own threads
  void ForwardConfigChange(ConfigAppliedEvent Event);

  // instances only exist once their device has been plugged in, so anything
  // that has to be built per instance - a split screen menu page, say - has to
  // be able to see the list rather than be told about it up front
  const std::vector<std::unique_ptr<GameInstance>>& GetInstances() const;

  // the game is starting: every seat plays as FirstPlayerId + its index in
  // the simulation (PlayerNumbering.h), a seat taken this frame included.
  // only the first call counts, until a game is left (ForgetPlayerIds)
  void AssignPlayerIds(int FirstPlayerId);

  // the game was left: the ids handed out were that game's, and the next
  // game gives them out again (AssignPlayerIds). each viewport goes back to
  // being drawn for its own instance's number
  void ForgetPlayerIds();

 private:
  // declared before the instances, which report through it
  ErrorReporter InstanceReporter;

  std::vector<std::unique_ptr<GameInstance>> GameInstances;

  // viewports need to be stored
  std::unordered_map<GameInstance*, ViewPortController*> InstanceViewports;
  BS::thread_pool<>* InstanceThreadPool;

  // the main thread's inbox, handed to every instance for its requests
  EventQueue* MainInbox;
  ECSHelper* Factory;

  // builds the instance for a seat that has just been taken, and points the
  // seat's input at its inbox
  void RegisterNewInstance(Seat* NewSeat);

  // set by AssignPlayerIds
  std::optional<int> FirstPlayerId;

  // tells Instance, its viewport and the simulation its player id
  void AssignPlayerId(GameInstance* Instance);

  // tell every instance how big its viewport is now
  void RecalculateViewPortSizes();

  // the viewport Instance drives, or null, reported, if it has none
  ViewPortController* ViewportOf(GameInstance* Instance);

  // non thread safe requests that must be handled here
  void MoveViewport2DOrbit(UpstreamOrbitViewport2DEvent Event);

  void ChangeOrbitDepth(ChangeOrbitDepthEvent Event);

  // a new instance is made for each new seat the listener reports
  InputListener* DeviceListener;
};
