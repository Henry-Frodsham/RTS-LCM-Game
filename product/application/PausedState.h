// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "BaseState.h"
#include "engine/input/InputDevice.h"
#include "engine/ui/GenericButton.h"

// the pause menu, opened and closed by the pause button (escape, or the guide
// button in the middle of a pad) from the game. pausing is everyone's: the
// whole application pauses, and each player gets this page on their own
// viewport, so any of them can resume. offline the simulation stops while it
// is up; online the other machines can't be stopped, so only the menu opens.
// the game stays drawn behind it, with all its UI closed and the page drawn
// over anything else
class PauseState : public BaseState {
 public:
  // Device and Owner are the player whose viewport it is drawn on, as an
  // instance's menu is
  PauseState(EventQueue* CallBacksQueue, InputDevice* PageDevice, int Owner);

  // the layer its page is raised to, over any window (kLayersPerDepth each)
  static constexpr int kPauseLayer = 1000000;

 protected:
  void OnInit() override;
  void OnEnter() override;

 private:
  InputDevice* Device;

  GenericButton* ResumeButton;
  GenericButton* MenuButton;
};
