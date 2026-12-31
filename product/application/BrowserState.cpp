// Copyright (c) 2026 Henry Frodsham
#include "BrowserState.h"

#include <fmt/format.h>

#include <string>
#include <utility>
#include <vector>

#include "LobbyState.h"
#include "engine/render/RenderSystem.h"
#include "render/GlobeEvent.h"

namespace {
// the list runs down the middle of the popup. games past the last row aren't
// listed, but are counted
constexpr int RowCount = 7;
constexpr float RowX = 0.5f;
constexpr float FirstRowY = 0.3f;
constexpr float RowSpacing = 0.055f;
constexpr float AddressY = 0.73f;
}  // namespace

BrowserState::BrowserState(EventQueue* CallBacksQueue)
    : BaseOptionState(CallBacksQueue, AppState::BROWSER, nullptr,
                      PrimaryStateOwner(), "browser"),
      StatusText(nullptr),
      Address(nullptr),
      Searching("looking for games on this network") {}

BaseOptionState::PageLayout BrowserState::Layout() const {
  PageLayout Popup;
  Popup.Popup = {0.2f, 0.12f, 0.6f, 0.76f};
  Popup.Back = {0.775f, 0.155f};
  Popup.BackCaption = "x";
  Popup.Apply = {0.69f, AddressY + 0.015f};
  return Popup;
}

void BrowserState::OnBindSettings() {
  StatusText = CreateElement<UILabel>(PageElementName("status"), "",
                                      std::vector<float>{0.5f, 0.2f},
                                      GetOwner());
  for (int Row = 0; Row < RowCount; ++Row) {
    Rows.push_back(CreateElement<GenericButton>(
        PageElementName(fmt::format("game_{}", Row)), "",
        std::vector<float>{RowX,
                           FirstRowY + RowSpacing * static_cast<float>(Row)},
        GetDevice(),
        [Row](EventQueue& Queue, float MouseX, float MouseY) {
          Queue.Enqueue(JoinLanGameEvent{static_cast<size_t>(Row)});
        },
        AppQueue, GetOwner()));
  }

  CreateElement<UILabel>(PageElementName("address_hint"),
                         "or join by address",
                         std::vector<float>{0.4f, AddressY - 0.035f},
                         GetOwner());
  ConfigManager* Net = Config("NetSettings");
  Address = CreateElement<UITextEntry>(
      PageElementName("address"), std::vector<float>{0.27f, AddressY}, 0.26f,
      GetDevice(), nullptr, AppQueue, GetOwner(),
      Net->GetValueOrDefault<std::string>("HostAddress"));
  // an address unchanged isn't an edit, and doesn't rewrite the file
  AddStager([this, Net]() {
    const std::string Typed = Address->GetText();
    if (Typed != Net->GetValueOrDefault<std::string>("HostAddress")) {
      Net->StageValue<std::string>("HostAddress", Typed);
    }
  });
  AddRefresher([this, Net]() {
    Address->SetText(Net->GetValueOrDefault<std::string>("HostAddress"));
  });
}

// a list from the last visit is stale: the browser starts afresh
void BrowserState::OnPageEnter() {
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      ChangeGlobeVisibilityEvent(false));
  Lines.clear();
  DrawGames();
}

// the address is written by now, and the lobby reads it from there
void BrowserState::OnApplied() {
  AppQueue->Enqueue(OpenLobbyEvent{NetOptions::Role::Join});
}

void BrowserState::ShowGames(const std::vector<LanGame>& Games) {
  std::vector<std::string> Listed;
  for (const LanGame& Game : Games) {
    Listed.push_back(LanGameLine(Game));
  }
  if (Listed == Lines) {
    return;
  }
  Lines = std::move(Listed);
  if (IsActive()) {
    DrawGames();
  }
}

void BrowserState::ShowSearching(const std::string& Text) {
  Searching = Text;
  if (IsActive()) {
    DrawGames();
  }
}

void BrowserState::DrawGames() {
  if (Lines.empty()) {
    StatusText->SetText(Searching);
  } else {
    StatusText->SetText(fmt::format("{} {} found", Lines.size(),
                                    Lines.size() == 1 ? "game" : "games"));
  }
  for (size_t Row = 0; Row < Rows.size(); ++Row) {
    GenericButton* Button = Rows[Row];
    if (Row >= Lines.size()) {
      Button->ChangeVisibility(false);
      continue;
    }
    Button->SetText(Lines[Row]);
    Button->ChangeVisibility(true);
  }
}
