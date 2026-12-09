// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <BS_thread_pool.hpp>
#include <thread>  // NOLINT(build/include_order)
#include <unordered_map>  // NOLINT(build/include_order)
#include <vector>  // NOLINT(build/include_order)

#include "ConfigEvent.h"
#include "ECSHelper.h"
#include "ErrorReporter.h"
#include "EventBus.h"
#include "EventQueue.h"
#include "GameInstance.h"
#include "InputListener.h"
#include "InputTranslator.h"
#include "InstanceEvent.h"
#include "InteractionWheel.h"
#include "PlayerUI.h"
#include "RenderSystem.h"
#include "ResizeEvent.h"
#include "ViewPortController.h"

// the class that "holds the reigns" over all instances

class InstanceOverseer {
 public:
  // the overseer runs on the main thread, so it has no inbox of its own. what
  // the instances send up arrives in the main thread's one inbox, AppInbox,
  // and is handled by what the overseer subscribes on AppBus
  InstanceOverseer(InputListener* ParentListener, ECSHelper* Interactor,
                   EventBus* AppBus, EventQueue* AppInbox);
  void ReviseAndUpdate(float DeltaTime);

  // hand a config reload down to every instance, on their own threads
  void ForwardConfigChange(ConfigAppliedEvent Event);

  // instances only exist once their device has been plugged in, so anything
  // that has to be built per instance - a split screen menu page, say - has to
  // be able to see the list rather than be told about it up front
  const std::vector<GameInstance*>& GetInstances() const;

 private:
  std::vector<GameInstance*> GameInstances;

  // viewports need to be stored
  std::unordered_map<GameInstance*, ViewPortController*> InstanceViewports;
  BS::thread_pool<> InstanceThreadPool;

  // the main thread's inbox, handed to every instance for its requests
  EventQueue* MainInbox;
  ECSHelper* Factory;
  ErrorReporter* InstanceReporter;

  // builds the instance for a seat that has just been taken, and points the
  // seat's input at its inbox
  void RegisterNewInstance(Seat* NewSeat);

  // tell every instance how big its viewport is now
  void RecalculateViewPortSizes();

  // non thread safe requests that must be handled here
  void MoveViewport2DOrbit(UpstreamOrbitViewport2DEvent Event);

  void ChangeOrbitDepth(ChangeOrbitDepthEvent Event);

  // a new instance is made for each new seat the listener reports
  InputListener* DeviceListener;
};
