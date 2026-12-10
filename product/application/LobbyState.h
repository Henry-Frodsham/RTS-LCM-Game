// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>
#include <vector>

#include "BaseOptionState.h"
#include "net/LobbySeats.h"
#include "net/Lockstep.h"
#include "net/NetOptions.h"
#include "ui/UIDropdown.h"
#include "ui/UILabel.h"
#include "ui/UINumberEntry.h"

// the main menu's play button, the join page's join button, and the lobby's
// session choice: a lobby for a game on this machine (Offline), or for
// hosting or joining a match. the address, port and most machines come from
// the NetSettings config
struct OpenLobbyEvent {
  NetOptions::Role Mode;
};

// the lobby's start button, once its globe settings are written
struct StartGameEvent {};

// where a game is set up before it is played, in a popup over the main menu:
// whether it is played here or hosted for other machines, the globe it is
// played on, and every seat in it, listed in player order, each boxed, in a
// box round them all. a machine's split screen seats branch off its first.
// the keyboard and mouse drive it; a pad joins by pressing A and leaves by
// pressing B (InputListener). x closes it for the menu, start applies the
// globe settings and starts the game
class LobbyState : public BaseOptionState {
 public:
  explicit LobbyState(EventQueue* CallBacksQueue);

  // a guest sees the host's globe settings as text, and has no start button
  // or session choice
  enum class Role { Local, Host, Guest };
  void SetRole(Role NewRole);

  void ShowStatus(const std::string& Text) const;

  // the globe settings the sliders are on, written or not: Seed,
  // Subdivisions and Radius
  MatchSettings CurrentTerms() const;
  // a guest's: the host's globe settings
  void ShowTerms(const MatchSettings& Terms) const;

  // one line per seat, in order. only redrawn when they change
  void ShowSeats(const std::vector<LobbySeatLine>& Lines);

 protected:
  void OnBindSettings() override;
  void OnPageEnter() override;
  PageLayout Layout() const override;
  std::string ApplyCaption() const override { return "start"; }
  void OnApplied() override;

 private:
  void DrawSeats();
  // shows what Lobby's role is shown, and hides the rest
  void DrawRole();

  Role Lobby = Role::Local;
  UIDropdown* Session;
  GenericSlider* Subdivisions;
  UINumberEntry* Seed;
  GenericSlider* Radius;
  UIGroupedBoundBox* World;
  UILabel* TermsText;
  UILabel* StatusText;
  std::vector<UILabel*> SeatRows;
  std::vector<LobbySeatLine> Seats;
};
