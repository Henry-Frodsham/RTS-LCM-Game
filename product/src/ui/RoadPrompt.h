// Copyright (c) 2026 Henry Frodsham
#pragma once
#include "engine/core/EventQueue.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/UIGroupedBoundBox.h"
#include "engine/ui/UILabel.h"
#include "input/InputTranslator.h"
#include "sim/InstanceInboxEvent.h"

// the two popups of laying a road, at the top of the screen so the ground the
// road crosses stays in view. the first, "Confirm road end", tells the player
// what to do and how to give up; it has no buttons, as the end is picked on the
// ground. the second, "Build road?", asks once the end is locked, and its
// buttons are pressed on the main thread, reaching the instance's inbox as
// RoadBuildConfirmedCommand / RoadBuildCancelledCommand
class RoadPrompt {
 public:
  enum class Step { Hidden, ConfirmEnd, BuildRoad };

  RoadPrompt(InputTranslator* Translator, EventQueue* Inbox, int ThreadId);

  void Show(Step Next);
  // what the road being placed would cost, on both popups. nothing is shown
  // for a quote that is not Valid
  void ShowQuote(const RoadQuoteEvent& Quote);
  Step Current() const { return Shown; }

 private:
  void Apply();

  UILabel EndTitle;
  UILabel EndHint;
  UILabel EndPrice;
  UIGroupedBoundBox EndBox;

  UILabel BuildTitle;
  UILabel BuildPrice;
  GenericButton Confirm;
  GenericButton Cancel;
  UIGroupedBoundBox BuildBox;

  Step Shown = Step::Hidden;
};
