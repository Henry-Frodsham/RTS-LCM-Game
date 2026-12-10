// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>

#include "BaseState.h"
#include "net/NetOptions.h"
#include "ui/GenericButton.h"

// the main menu's host and join buttons. the address, port and number of
// machines come from the NetSettings config
struct OpenLobbyEvent {
  NetOptions::Role Mode;
};

// the lobby's back button: give up on the match and go back to the menu
struct LeaveLobbyEvent {};

// while this machine hosts or joins a match, until every machine is in and
// the game starts loading. it only shows how the lobby is going, which the
// application tells it, and offers a way back
class LobbyState : public BaseState {
 public:
  explicit LobbyState(EventQueue* CallBacksQueue);

  void ShowStatus(const std::string& Text) const;

 protected:
  void OnInit() override;

 private:
  GenericButton* StatusText;
  GenericButton* BackButton;
};
