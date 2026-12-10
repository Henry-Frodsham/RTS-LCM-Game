// Copyright (c) 2026 Henry Frodsham
#include "LobbyState.h"

#include <fmt/format.h>

#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "render/GlobeEvent.h"
#include "render/RenderSystem.h"

namespace {
// the seat list runs down the right of the popup, beside the globe settings
// on its left, each row starting at SeatColumnX, or BranchIndent further
// right for a split screen seat. a row's box is about 0.063 tall, so rows are
// spaced clear of each other. more seats than rows end in a line saying how
// many more
constexpr int SeatRowCount = 8;
constexpr float SeatColumnX = 0.53f;
constexpr float BranchIndent = 0.03f;
constexpr float FirstSeatY = 0.27f;
constexpr float SeatRowSpacing = 0.072f;
float SeatRowY(size_t Row) {
  return FirstSeatY + SeatRowSpacing * static_cast<float>(Row);
}
// under the globe settings, the middle of their column
constexpr float LeftColumnX = 0.26f;
// what each of the session choices opens: a local game, then hosting
NetOptions::Role SessionMode(size_t Chosen) {
  return Chosen == 0 ? NetOptions::Role::Offline : NetOptions::Role::Host;
}
}  // namespace

LobbyState::LobbyState(EventQueue* CallBacksQueue)
    : BaseOptionState(CallBacksQueue, AppState::LOBBY, nullptr,
                      PrimaryStateOwner(), "lobby"),
      Subdivisions(nullptr),
      Seed(nullptr),
      Radius(nullptr),
      Session(nullptr),
      World(nullptr),
      TermsText(nullptr),
      StatusText(nullptr) {}

BaseOptionState::PageLayout LobbyState::Layout() const {
  PageLayout Popup;
  Popup.Popup = {0.08f, 0.08f, 0.84f, 0.84f};
  Popup.FirstSlot = {0.13f, 0.3f};
  Popup.Back = {0.895f, 0.115f};
  Popup.BackCaption = "x";
  Popup.Apply = {0.86f, 0.87f};
  return Popup;
}

// read once, when the globe is built: start writes them first
void LobbyState::OnBindSettings() {
  Subdivisions = BindSlider<unsigned int>("subdivisions", "Subdivisions",
                                          "GlobeSettings", "NumSubdivisions",
                                          10.f, 300.f);
  Seed = BindNumberEntry("seed", "World Seed", "GlobeSettings",
                         "CreationSeed");
  Radius = BindSlider<float>("radius", "Planet Radius", "GlobeSettings",
                             "PlanetRadius", 0.1f, 2.f);
  World = GroupControls("world", {Subdivisions, Seed, Radius});

  const auto Caption = [this](const std::string& Name, const std::string& Text,
                              std::vector<float> Centre) {
    return CreateElement<UILabel>(PageElementName(Name), Text,
                                  std::move(Centre), GetOwner());
  };
  StatusText = Caption("status", "", {0.5f, 0.13f});
  // in the order of SessionMode
  Session = CreateElement<UIDropdown>(
      PageElementName("session"),
      std::vector<std::string>{"local game", "online: host"},
      std::vector<float>{0.13f, 0.19f}, 0.26f, GetDevice(),
      [](EventQueue& Queue, size_t Chosen) {
        Queue.Enqueue(OpenLobbyEvent{SessionMode(Chosen)});
      },
      AppQueue, GetOwner());
  TermsText = Caption("terms", "", {LeftColumnX, 0.37f});
  Caption("join_hint", "controllers: A to join, B to leave",
          {LeftColumnX, 0.63f});
  // each seat in a box of its own, and those in one round them all
  std::vector<const UIElement*> SeatBoxes;
  for (int Row = 0; Row < SeatRowCount; ++Row) {
    UILabel* Line = CreateElement<UILabel>(
        PageElementName(fmt::format("seat_{}", Row)), "",
        std::vector<float>{SeatColumnX, SeatRowY(Row)}, GetOwner(), 0.f);
    SeatRows.push_back(Line);
    SeatBoxes.push_back(CreateElement<UIGroupedBoundBox>(
        PageElementName(fmt::format("seat_box_{}", Row)),
        std::vector<const UIElement*>{Line}, GetOwner()));
  }
  CreateElement<UIGroupedBoundBox>(PageElementName("seats"), SeatBoxes,
                                   GetOwner());
}

// the world isn't built yet, and the last one isn't the next one
void LobbyState::OnPageEnter() {
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      ChangeGlobeVisibilityEvent(false));
  DrawSeats();
  DrawRole();
}

void LobbyState::SetRole(Role NewRole) {
  Lobby = NewRole;
  TermsText->SetText("world: waiting for the host");
  Session->SetChosen(NewRole == Role::Host ? 1 : 0);
  if (IsActive()) {
    DrawRole();
  }
}

void LobbyState::DrawRole() {
  const bool Guest = Lobby == Role::Guest;
  for (UIElement* Control :
       std::vector<UIElement*>{Subdivisions, Seed, Radius, World, Session,
                               GetApplyButton()}) {
    Control->ChangeVisibility(!Guest);
  }
  TermsText->ChangeVisibility(Guest);
}

MatchSettings LobbyState::CurrentTerms() const {
  MatchSettings Terms;
  Terms.Seed = Seed->GetNumber();
  Terms.Subdivisions =
      static_cast<uint32_t>(std::llround(Subdivisions->GetValue()));
  Terms.Radius = Radius->GetValue();
  return Terms;
}

void LobbyState::ShowTerms(const MatchSettings& Terms) const {
  TermsText->SetText(
      fmt::format("world: seed {}, subdivisions {}, radius {:.2f}", Terms.Seed,
                  Terms.Subdivisions, Terms.Radius));
}

void LobbyState::OnApplied() { AppQueue->Enqueue(StartGameEvent{}); }

void LobbyState::ShowStatus(const std::string& Text) const {
  StatusText->SetText(Text);
}

void LobbyState::ShowSeats(const std::vector<LobbySeatLine>& Lines) {
  if (Lines == Seats) {
    return;
  }
  Seats = Lines;
  if (IsActive()) {
    DrawSeats();
  }
}

void LobbyState::DrawSeats() {
  const size_t Rows = SeatRows.size();
  for (size_t Row = 0; Row < Rows; ++Row) {
    UILabel* Line = SeatRows[Row];
    if (Row >= Seats.size()) {
      Line->ChangeVisibility(false);
      continue;
    }
    const bool Overflows = Row == Rows - 1 && Seats.size() > Rows;
    const bool Branch = !Overflows && Seats[Row].Branch;
    Line->MoveTo({SeatColumnX + (Branch ? BranchIndent : 0.f), SeatRowY(Row)});
    Line->SetText(Overflows ? fmt::format("and {} more", Seats.size() - Row)
                            : Seats[Row].Text);
    Line->ChangeVisibility(true);
  }
}
