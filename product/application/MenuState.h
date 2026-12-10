// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "BaseState.h"
#include "LobbyState.h"
#include "ui/GenericButton.h"
#include "ui/UITextEntry.h"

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
  GenericButton* WorldGenerationButton;
  GenericButton* HostButton;
  GenericButton* JoinButton;
  // to try typing into, until a page has a real use for one
  UITextEntry* TestEntry;
};
