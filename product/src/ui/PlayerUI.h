// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include "instance/Player.h"
#include "sim/Biome.h"
#include "engine/render/RenderSystem.h"
#include "sim/SimCommand.h"
#include "sim/WorldEvent.h"
#include "ui/CaravanPanel.h"
#include "ui/CityManagementTab.h"
#include "ui/LensBar.h"
#include "engine/ui/UIBackdrop.h"
#include "engine/ui/UILabel.h"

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
  // hides the city tab while the player places something on the globe, which
  // it would cover, and shows the selected city's again afterwards
  void StandAside(bool Placing);
  // the selected city's people, shown on its management tab
  void ApplyCityPopulation(const ClassCounts& Heads,
                           int32_t Capacity = kNoCapacity);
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
  // the player's selected caravan, or none, on the caravan panel
  void ApplyCaravan(const std::optional<CaravanReport>& Caravan);
  // a window or panel is open over the game: the city tab with its windows,
  // or the caravan panel
  bool HasPanelOpen() const;
  // scrolls the open window that scrolls (CityManagementTab::Scroll), or
  // returns false for the camera to zoom instead
  bool Scroll(float Notches);
  // the player's money, in the bar along the top of the screen, as
  // MoneyEvent sends it, followed by its Trend, what it is gaining or
  // losing a minute, unless that is none: "Money: 120 (-1.8/min)"
  void ShowMoney(int64_t Money, int64_t Trend = 0);
  // the coins in the player's investment pool, beside the money: "Pool: 40"
  void ShowPool(int64_t Pool);
  // the biome under the cursor in the bottom right corner, hidden with none
  void ShowBiome(std::optional<BiomeType> Biome);
  // the corner label's text for a biome: "Biome: Forest"
  static std::string BiomeText(BiomeType Biome);
  // shows the top bar while the player is in the game, and hides it on any
  // menu, closing the city tab and caravan panel with it. it starts hidden,
  // as the instance is made on the main menu
  void ShowInGame(bool InGame);
  // the game is over: the money and the pool read none again, as they did
  // when the instance was made. the bar, the city tab, the caravan panel and
  // the lens are put away by ShowInGame(false), which the instance calls as
  // it leaves the game
  void Reset();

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
  CaravanPanel Caravans;
  LensBar Lens;
  // the bar spanning the top of the screen, and its money's value
  UIBackdrop TopBar;
  std::string MoneyName;
  std::string PoolName;
  std::unique_ptr<UILabel> BiomeLabel;
  bool InGame = false;
  // the selection's city, which the tab is for unless it stands aside
  std::optional<std::string> SelectedCity;
  bool Aside = false;
  std::optional<BiomeType> ShownBiome;
};
