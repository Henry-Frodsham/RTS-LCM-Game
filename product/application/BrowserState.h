// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <string>
#include <vector>

#include "BaseOptionState.h"
#include "engine/net/LanDiscovery.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/UILabel.h"
#include "engine/ui/UITextEntry.h"

// a row of the browser was pressed: join the match listed there
struct JoinLanGameEvent {
  size_t Row;
};

// the main menu's join page, in a popup over it: the matches hosted on this
// network, one button each, as a LanBrowser finds them, and a box for the
// address of a host anywhere else. join saves the address typed to the
// NetSettings config and joins it
class BrowserState : public BaseOptionState {
 public:
  explicit BrowserState(EventQueue* CallBacksQueue);

  // in the order listed, which is the order rows are numbered in
  void ShowGames(const std::vector<LanGame>& Games);
  // what the list says when it is empty
  void ShowSearching(const std::string& Text);

 protected:
  void OnBindSettings() override;
  void OnPageEnter() override;
  PageLayout Layout() const override;
  std::string ApplyCaption() const override { return "join"; }
  void OnApplied() override;

 private:
  void DrawGames();

  std::vector<GenericButton*> Rows;
  UILabel* StatusText;
  UITextEntry* Address;
  std::vector<std::string> Lines;
  std::string Searching;
};
