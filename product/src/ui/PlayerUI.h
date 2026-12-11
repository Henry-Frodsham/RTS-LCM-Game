// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "instance/Player.h"
#include "render/RenderSystem.h"
#include "sim/SimCommand.h"
#include "sim/WorldEvent.h"
#include "ui/CityManagementTab.h"

class PlayerUI {
 public:
  // a project's button starts it through Commands, as the player SetPlayerId
  // names. none, in a test, starts nothing
  PlayerUI(Player* player, int ThreadId, CommandInbox* Commands = nullptr);

  // wires the city tab's buttons to the instance's inbox and bus
  void Listen(EventBus& InstanceBus, EventQueue* Inbox, InputDevice* Device);

  void Update();

  // what the simulation made of the player's last selection command: the
  // selected city's management tab opens, or closes with none selected
  void ApplySelectionResult(const SelectionResult& Result);
  // the selected city's people, shown on its management tab
  void ApplyCityPopulation(const ClassCounts& Heads, int32_t Capacity);
  // what it can build, and how far it is, in its projects window
  void ApplyCityProjects(const CityProjectsEvent& Projects);
  void SetPlayerId(int PlayerId) { SimPlayerId = PlayerId; }
  // and its stock of each resource, shown in its market window
  void ApplyCityResources(const ResourceCounts& Stock);

 private:
  void SetUp();

  Player* GamePlayer;

  int KnownCities = 0;
  int KnownUnits = 0;
  int KnownAUnits = 0;
  int KnownACities = 0;
  int KnownProd = 0;
  float KnownProg = 0.f;
  int Id;
  CommandInbox* Commands;
  int SimPlayerId;
  CityManagementTab CityTab;
};
