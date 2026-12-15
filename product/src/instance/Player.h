// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <cstdint>

#include "instance/PlayerConstructionInfo.h"

// the cities a player may found from the interaction wheel at the start
inline constexpr int kStartingCities = 2;

// stores and handles player information, unique to a game instance thread
class Player {
 public:
  explicit Player(int PlayerId);
  ~Player() {}

  // void PlaceCity(ECSHelper* Factory, Ogre::Vector3 Pos);

  CityConstructionInfo PreCityPlace();
  UnitConstructionInfo PreUnitPlace();

  // unit production the simulation has credited this player with, from a
  // UnitProgressEvent on the instance's inbox. called on the instance's
  // thread, never the world's
  void AddUnitProgress(float Progress);

  // the game this player was in is over: back to what a new player starts
  // with, as though nothing had been placed or earned
  void Reset();

  int Cities = 0;
  int Units = 0;
  int AvailableCities = kStartingCities;
  int AvailableUnits = 1;
  // the simulation's last word on this player's money (MoneyEvent). the
  // simulation spends it, and checks it again (Treasury.h)
  int64_t Money = 0;

  int UnitProduction = 0;
  // 0-100
  float UnitProdProg = 0.f;

 private:
  void OnUnitPlace();
  void OnIncome();

  int Id;
};
