// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "instance/Player.h"
#include "render/RenderSystem.h"

class PlayerUI {
 public:
  PlayerUI(Player* player, int ThreadId);

  void Update();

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
};
