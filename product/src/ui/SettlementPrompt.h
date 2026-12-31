// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "engine/core/EventQueue.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/UIGroupedBoundBox.h"
#include "engine/ui/UILabel.h"
#include "input/InputTranslator.h"
#include "sim/PlacementSurvey.h"
#include "ui/ResourceTable.h"

// what a player placing a city or village is asked, at the top of the screen
// so the ground stays in view, as RoadPrompt is: first to pick a spot, and
// once it is locked, "Place city here?", whose buttons are pressed on the main
// thread and reach the instance's inbox as SettlementConfirmedCommand /
// SettlementCancelledCommand. through both, it says whether the spot will do,
// or why not, and a table down the right shows what the ground there offers
// (ResourceTable)
class SettlementPrompt {
 public:
  enum class Step { Hidden, PickSpot, Confirm };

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

  // one for each list of goods there has been, a city's and a village's, made
  // when first surveyed, and which of them the last survey is in: past the
  // end for one that lists none
  std::vector<std::unique_ptr<ResourceTable>> Tables;
  std::size_t Listed = 0;

  int Thread;
  Step Shown = Step::Hidden;
  bool Known = false;
  bool Valid = false;
};
