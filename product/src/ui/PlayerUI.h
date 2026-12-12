// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <cstdint>
#include <string>

#include "instance/Player.h"
#include "render/RenderSystem.h"
#include "sim/SimCommand.h"
#include "sim/WorldEvent.h"
#include "ui/CityManagementTab.h"
#include "ui/UIBackdrop.h"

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
  void ApplyCityPopulation(const ClassCounts& Heads, int32_t Capacity,
                           const ClassCounts& Met = AllMet());
  // what it can build, and how far it is, in its projects window
  void ApplyCityProjects(const CityProjectsEvent& Projects);
  // its classes' heads, living, income and savings, in its population
  // window
  void ApplyCityClasses(const CityPopulationEvent& Classes);
  // and its buildings and security, in its buildings window
  void ApplyCityBuildings(const CityBuildingsEvent& Buildings);
  void SetPlayerId(int PlayerId) { SimPlayerId = PlayerId; }
  // and its market, shown in its market window
  void ApplyCityResources(const MarketReport& Market);
  // scrolls the open window that scrolls (CityManagementTab::Scroll), or
  // returns false for the camera to zoom instead
  bool Scroll(float Notches);
  // the player's money, in the bar along the top of the screen, as
  // MoneyEvent sends it, followed by its Trend, what it is gaining or
  // losing a minute, unless that is none: "Money: 120 (-1.8/min)"
  void ShowMoney(int64_t Money, int64_t Trend = 0);
  // shows the top bar while the player is in the game, and hides it on any
  // menu. it starts hidden, as the instance is made on the main menu
  void ShowInGame(bool InGame);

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
  // the bar spanning the top of the screen, and its money's value
  UIBackdrop TopBar;
  std::string MoneyName;
};
