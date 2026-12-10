// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "BaseState.h"
#include "LobbyState.h"
#include "ui/GenericButton.h"

class MenuState : public BaseState {
 public:
  explicit MenuState(EventQueue* CallBacksQueue);

 protected:
  void OnInit() override;

 private:
  GenericButton* PlayButton;
  GenericButton* OptionButton;
  GenericButton* WorldGenerationButton;
  GenericButton* HostButton;
  GenericButton* JoinButton;
};
