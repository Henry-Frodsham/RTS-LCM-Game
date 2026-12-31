// Copyright (c) 2025 Henry Frodsham
#include "PausedState.h"

#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/ui/UIGroupedBoundBox.h"
#include "render/GlobeEvent.h"

PauseState::PauseState(EventQueue* CallBacksQueue, InputDevice* PageDevice,
                       int Owner)
    : BaseState(CallBacksQueue, AppState::PAUSE, Owner),
      Device(PageDevice),
      ResumeButton(nullptr),
      MenuButton(nullptr) {}

void PauseState::OnInit() {
  // both are everyone's, as pausing is
  ResumeButton = CreateElement<GenericButton>(
      "pause_resume", "resume", std::vector<float>{0.5f, 0.47f}, Device,
      [](EventQueue& Queue, float MouseX, float MouseY) {
        Queue.Enqueue(ChangeStateEvent{AppState::GAME});
      },
      AppQueue, GetOwner(), 0.5f, -1.f, kPauseLayer);
  MenuButton = CreateElement<GenericButton>(
      "pause_menu", "menu", std::vector<float>{0.5f, 0.53f}, Device,
      [](EventQueue& Queue, float MouseX, float MouseY) {
        Queue.Enqueue(ChangeStateEvent{AppState::MENU});
      },
      AppQueue, GetOwner(), 0.5f, -1.f, kPauseLayer);

  CreateElement<UIGroupedBoundBox>(
      "pause_group", std::vector<const UIElement*>{ResumeButton, MenuButton},
      GetOwner(), kPauseLayer);
}

// the game it paused stays in view behind the menu
void PauseState::OnEnter() {
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      ChangeGlobeVisibilityEvent(true));
}
