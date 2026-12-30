// Copyright (c) 2025 Henry Frodsham
#include "MenuState.h"

#include <vector>

#include "render/GlobeEvent.h"

MenuState::MenuState(EventQueue* CallBacksQueue)
    : BaseState(CallBacksQueue, AppState::MENU, PrimaryStateOwner()),
      PlayButton(nullptr),
      OptionButton(nullptr),
      JoinButton(nullptr) {}

void MenuState::OnInit() {
  // a game starts in its lobby, where the players sit down, the world is set
  // up, and the game is played on this machine or hosted for others
  PlayButton = CreateElement<GenericButton>(
      "menu_play", "play", std::vector<float>{0.5f, 0.5f}, nullptr,
      [](EventQueue& Queue, float MouseX, float MouseY) {
        Queue.Enqueue(OpenLobbyEvent{NetOptions::Role::Offline});
      },
      AppQueue, PrimaryStateOwner());
  OptionButton = CreateElement<GenericButton>(
      "menu_option", "options", std::vector<float>{0.5f, 0.56f}, nullptr,
      [](EventQueue& Queue, float MouseX, float MouseY) {
        Queue.Enqueue(ChangeStateEvent{AppState::MAIN_OPTION,
                                       PrimaryStateOwner()});
      },
      AppQueue, PrimaryStateOwner());

  // a match another machine hosts, found on this network or by address
  JoinButton = CreateElement<GenericButton>(
      "menu_join", "join", std::vector<float>{0.5f, 0.62f}, nullptr,
      [](EventQueue& Queue, float MouseX, float MouseY) {
        Queue.Enqueue(
            ChangeStateEvent{AppState::BROWSER, PrimaryStateOwner()});
      },
      AppQueue, PrimaryStateOwner());
}

void MenuState::OnEnter() {
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      ChangeGlobeVisibilityEvent(false));
}
