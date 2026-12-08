// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "PlayerConstructionInfo.h"

// stores and handles player information, unique to a game instance thread
class Player {
 public:
  explicit Player(int PlayerId);
  ~Player() {}

  // void PlaceCity(ECSHelper* Factory, Ogre::Vector3 Pos);

  CityConstructionInfo PreCityPlace();
  UnitConstructionInfo PreUnitPlace();

  // unit production the simulation has credited this player with since the
  // instance last asked (ECSHelper::TakeUnitProgress). it used to arrive as
  // an event the world thread queued on this player directly
  void AddUnitProgress(float Progress);

  int Cities = 0;
  int Units = 0;
  int AvailableCities = 1;
  int AvailableUnits = 1;

  int UnitProduction = 0;
  // 0-100
  float UnitProdProg = 0.f;

 private:
  void OnUnitPlace();
  void OnIncome();

  int Id;
};
