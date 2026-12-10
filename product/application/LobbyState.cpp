// Copyright (c) 2026 Henry Frodsham
#include "LobbyState.h"

#include <string>
#include <vector>

LobbyState::LobbyState(EventQueue* CallBacksQueue)
    : BaseState(CallBacksQueue, AppState::LOBBY),
      StatusText(nullptr),
      BackButton(nullptr) {}

void LobbyState::OnInit() {
  // a caption rather than a button: pressing it does nothing
  StatusText = CreateElement<GenericButton>(
      "lobby_status", "starting", std::vector<float>{0.5f, 0.5f}, nullptr,
      [](EventQueue& Queue, float MouseX, float MouseY) {}, AppQueue,
      PrimaryStateOwner());
  BackButton = CreateElement<GenericButton>(
      "lobby_back", "back", std::vector<float>{0.5f, 0.56f}, nullptr,
      [](EventQueue& Queue, float MouseX, float MouseY) {
        Queue.Enqueue(LeaveLobbyEvent{});
      },
      AppQueue, PrimaryStateOwner());
}

void LobbyState::ShowStatus(const std::string& Text) const {
  StatusText->SetText(Text);
}
