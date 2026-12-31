// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "BaseState.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/GenericSlider.h"
#include "render/GlobeEvent.h"
#include "engine/render/RenderSystem.h"

class GameState : public BaseState {
 public:
  explicit GameState(EventQueue* CallBacksQueue);

 protected:
  void OnInit() override;
  void OnEnter() override;
  // nothing on leaving: the pause menu is drawn over the world, and a state
  // that needs it out of the way (the menu) hides it as it is entered

 private:
  void SetGlobeVisible(bool Visible);
};
