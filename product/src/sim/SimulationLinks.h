// Copyright (c) 2026 Henry Frodsham
#pragma once
#include "engine/core/EventQueue.h"
#include "sim/Globe.h"

// everything the simulation (WorldManager, ECSHelper) is given to reach
// outside itself. it is handed these rather than reaching for the
// RenderSystem singleton, so it depends on no renderer and can be built in a
// test with a queue nobody reads and no globe at all.
struct SimulationLinks {
  // where render events (UnitRenderEvent.h) go. must not be null: a test that
  // has no renderer passes a queue of its own and never dispatches it
  EventQueue* RenderQueue = nullptr;

  // the globe the simulation starts with. the game starts with none: the
  // globe is built on a worker after the simulation exists, and the render
  // side sends it, once complete, as a GlobeBuiltEvent on
  // ECSHelper::LinkInbox. a test can hand one in here instead
  const Globe* World = nullptr;
};

// what other threads send the simulation on ECSHelper::LinkInbox: how it is
// wired to the rest of the game, rather than anything a player asked for
// (those are SimCommands, on ECSHelper::CommandQueue). applied at the start
// of a tick, before that tick's commands

// the globe has been built. it is never changed after, so the simulation may
// keep the pointer and read it on its own thread
struct GlobeBuiltEvent {
  const Globe* World;
  explicit GlobeBuiltEvent(const Globe* Built) : World(Built) {}
};

// where the simulation sends what it has for PlayerId (InstanceInboxEvent.h):
// their instance's one inbox. results for a player whose inbox it doesn't
// know yet are held until it does. a null Inbox forgets the player's inbox
struct RegisterPlayerInboxEvent {
  int PlayerId;
  EventQueue* Inbox;
  RegisterPlayerInboxEvent(int Id, EventQueue* PlayerInbox)
      : PlayerId(Id), Inbox(PlayerInbox) {}
};

// the game has been left for the menu: the simulation forgets the match it
// was in. every entity goes, each as it would alone, and nothing of the
// match is left for a later one to inherit (ECSHelper::ClearWorld, and
// whatever else holds part of it, which subscribes to this as well)
struct ClearWorldEvent {};
