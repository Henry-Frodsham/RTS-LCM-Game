// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <cstddef>
#include <string>

#include "core/EventQueue.h"
#include "input/InputTranslator.h"
#include "sim/PlacementSurvey.h"
#include "ui/GenericButton.h"
#include "ui/UIGroupedBoundBox.h"
#include "ui/UILabel.h"

// what a player placing a city or village is asked, at the top of the screen
// so the ground stays in view, as RoadPrompt is: first to pick a spot, and
// once it is locked, "Place city here?", whose buttons are pressed on the main
// thread and reach the instance's inbox as SettlementConfirmedCommand /
// SettlementCancelledCommand. through both, it says whether the spot will do,
// or why not, and a panel down the right lists what the ground there offers,
// each resource coloured from red on poor ground to green on rich
class SettlementPrompt {
 public:
  enum class Step { Hidden, PickSpot, Confirm };
  // the most resources listed. the last says how many more there are
  static constexpr std::size_t kResourceLines = 8;

  SettlementPrompt(InputTranslator* Translator, EventQueue* Inbox,
                   int ThreadId);

  // a settlement called What ("city") is to be placed, with nothing known of
  // its ground yet
  void Open(const std::string& What);
  void Show(Step Next);
  void ShowSurvey(const PlacementSurveyEvent& Survey);
  Step Current() const { return Shown; }

 private:
  void Apply();

  UILabel PickTitle;
  UILabel PickHint;
  UILabel ConfirmTitle;
  // one or the other shows, once the spot is known
  UILabel Good;
  UILabel Bad;
  GenericButton Confirm;
  GenericButton Cancel;
  UIGroupedBoundBox Box;

  UILabel Ground;
  UILabel ResourceTitle;
  std::array<UILabel, kResourceLines> Resources;
  UIGroupedBoundBox DetailsBox;

  Step Shown = Step::Hidden;
  bool Known = false;
  bool Valid = false;
  std::size_t Listed = 0;
};
