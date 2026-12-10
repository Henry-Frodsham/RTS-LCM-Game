// Copyright (c) 2025 Henry Frodsham
#include "MenuState.h"

#include <string>
#include <vector>

MenuState::MenuState(EventQueue* CallBacksQueue)
    : BaseState(CallBacksQueue, AppState::MENU, PrimaryStateOwner()),
      PlayButton(nullptr),
      OptionButton(nullptr),
      WorldGenerationButton(nullptr),
      HostButton(nullptr),
      JoinButton(nullptr),
      TestEntry(nullptr) {}

void MenuState::OnInit() {
  // starting the game is the one thing here that is not just this instance's,
  // so it is the one press that is addressed to everybody. it leads to the
  // loading state rather than straight into the game, because the world it
  // needs is built from this press rather than from startup
  PlayButton = CreateElement<GenericButton>(
      "menu_play", "play", std::vector<float>{0.5f, 0.5f}, nullptr,
      [](EventQueue& Queue, float MouseX, float MouseY) {
        Queue.Enqueue(ChangeStateEvent{AppState::LOADING});
      },
      AppQueue, PrimaryStateOwner());
  OptionButton = CreateElement<GenericButton>(
      "menu_option", "options", std::vector<float>{0.5f, 0.56f}, nullptr,
      [](EventQueue& Queue, float MouseX, float MouseY) {
        Queue.Enqueue(ChangeStateEvent{AppState::MAIN_OPTION,
                                       PrimaryStateOwner()});
      },
      AppQueue, PrimaryStateOwner());

  WorldGenerationButton = CreateElement<GenericButton>(
      "world_generation", "world generation", std::vector<float>{0.5f, 0.62f},
      nullptr,
      [](EventQueue& Queue, float MouseX, float MouseY) {
        Queue.Enqueue(
            ChangeStateEvent{AppState::GLOBE_OPTION, PrimaryStateOwner()});
      },
      AppQueue, PrimaryStateOwner());

  // a match with other machines, as the NetSettings config describes it
  HostButton = CreateElement<GenericButton>(
      "menu_host", "host", std::vector<float>{0.5f, 0.68f}, nullptr,
      [](EventQueue& Queue, float MouseX, float MouseY) {
        Queue.Enqueue(OpenLobbyEvent{NetOptions::Role::Host});
      },
      AppQueue, PrimaryStateOwner());
  JoinButton = CreateElement<GenericButton>(
      "menu_join", "join", std::vector<float>{0.5f, 0.74f}, nullptr,
      [](EventQueue& Queue, float MouseX, float MouseY) {
        Queue.Enqueue(OpenLobbyEvent{NetOptions::Role::Join});
      },
      AppQueue, PrimaryStateOwner());

  TestEntry = CreateElement<UITextEntry>(
      "menu_test_entry", std::vector<float>{0.425f, 0.8f}, 0.15f, nullptr,
      [](EventQueue&, const std::string&) {}, AppQueue, PrimaryStateOwner(),
      "type here");
}

void MenuState::OnEnter() {
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      ChangeGlobeVisibilityEvent(false));
}
