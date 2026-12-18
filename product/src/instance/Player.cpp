// Copyright (c) 2025 Henry Frodsham
#include "instance/Player.h"

#include <string>

Player::Player(int PlayerId) : Id(PlayerId) {}

// returns the mesh name and entity name, and updates players internal state
// before a new city
CityConstructionInfo Player::PreCityPlace() {
  CityConstructionInfo New = CityConstructionInfo(
      "CityNode_" + std::to_string(Id) + "_" + std::to_string(Cities),
      "CityEntity_" + std::to_string(Id) + "_" + std::to_string(Cities));
  Cities += 1;
  return New;
}

// returns the mesh name and entity name, internal state before a new unit
UnitConstructionInfo Player::PreUnitPlace() {
  UnitConstructionInfo New = UnitConstructionInfo(
      "UnitNode_" + std::to_string(Id) + "_" + std::to_string(Units),
      "UnitEntity_" + std::to_string(Id) + "_" + std::to_string(Units));
  Units += 1;
  return New;
}

void Player::AddUnitProgress(float Progress) {
  UnitProdProg += Progress;

  // while loop incase someone has so many cities that they manage to get more
  // than one unit per tick
  while (UnitProdProg >= 100.f) {
    UnitProdProg -= 100.f;
    AvailableUnits += 1;
  }
}

void Player::Reset() { *this = Player(Id); }
