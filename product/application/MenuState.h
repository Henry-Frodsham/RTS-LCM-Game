// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "BaseState.h"
#include "LobbyState.h"
#include "engine/ui/GenericButton.h"

class MenuState : public BaseState {
 public:
  explicit MenuState(EventQueue* CallBacksQueue);

 protected:
  void OnInit() override;
  // the menu is drawn over no world, a game left from the pause menu included
  void OnEnter() override;

 private:
  GenericButton* PlayButton;
  GenericButton* OptionButton;
  GenericButton* JoinButton;
};
