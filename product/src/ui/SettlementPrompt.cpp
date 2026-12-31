// Copyright (c) 2026 Henry Frodsham
#include "ui/SettlementPrompt.h"

#include <algorithm>
#include <memory>
#include <string>
#include <vector>

#include "ui/InteractionWheelCallbackCommands.h"
#include "ui/ScreenLayout.h"

namespace {
// centred across the viewport, below the top bar, in its 0-1 space
constexpr float kCentreX = 0.5f;
constexpr float kTitleY = kTopBarHeight + 0.05f;
constexpr float kStatusY = kTitleY + 0.035f;
constexpr float kHintY = kStatusY + 0.035f;
constexpr float kButtonY = kStatusY + 0.05f;
constexpr float kButtonGap = 0.07f;
constexpr char kHintColour[] = "#A0A0A0";
constexpr char kGoodColour[] = "#40D060";
constexpr char kBadColour[] = "#FF5040";

std::string BiomeName(BiomeType Biome) {
  const auto Index = static_cast<std::size_t>(Biome);
  return Index < kBiomeNames.size() ? std::string(kBiomeNames[Index]) : "";
}

std::string ProblemText(const PlacementSurveyEvent& Survey) {
  switch (Survey.Problem) {
    case PlacementProblem::None:
      return "";
    case PlacementProblem::NoCity:
      return "No city to found it from";
    case PlacementProblem::NoSlot:
      return "The city has all the villages it may";
    case PlacementProblem::BadGround:
      return "Can't stand on " + BiomeName(Survey.Biome);
    case PlacementProblem::TouchesSea:
      return "Too close to the sea";
    case PlacementProblem::TooFar:
      return "Too far from the city";
    case PlacementProblem::Crowded:
      return "Too close to another settlement";
    case PlacementProblem::NearCity:
      return "Too close to another city";
    case PlacementProblem::NoSettlers:
      return "The city hasn't the people to settle it";
    case PlacementProblem::Unaffordable:
      return "Not enough money: it costs " + std::to_string(Survey.Cost);
  }
  return "";
}
}  // namespace

SettlementPrompt::SettlementPrompt(InputTranslator* Translator,
                                   EventQueue* Inbox, int ThreadId)
    : PickTitle("settlement_pick_title", "", {kCentreX, kTitleY}, ThreadId),
      PickHint("settlement_pick_hint",
               "Press the interaction wheel bind to cancel",
               {kCentreX, kHintY}, ThreadId, 0.5f, kHintColour),
      ConfirmTitle("settlement_confirm_title", "", {kCentreX, kTitleY},
                   ThreadId),
      Good("settlement_good", "", {kCentreX, kStatusY},
           ThreadId, 0.5f, kGoodColour),
      Bad("settlement_bad", "", {kCentreX, kStatusY}, ThreadId, 0.5f,
          kBadColour),
      Confirm("settlement_confirm", "CONFIRM",
              {kCentreX - kButtonGap, kButtonY}, Translator->ManagedDevice,
              [](EventQueue& Queue, float, float) {
                Queue.Enqueue(SettlementConfirmedCommand{});
              },
              Inbox, ThreadId),
      Cancel("settlement_cancel", "CANCEL", {kCentreX + kButtonGap, kButtonY},
             Translator->ManagedDevice,
             [](EventQueue& Queue, float, float) {
               Queue.Enqueue(SettlementCancelledCommand{});
             },
             Inbox, ThreadId),
      Box("settlement_box",
          std::vector<const UIElement*>{&PickTitle, &PickHint, &ConfirmTitle,
                                        &Good, &Bad, &Confirm, &Cancel},
          ThreadId),
      Thread(ThreadId) {
  Apply();
}

void SettlementPrompt::Open(const std::string& What) {
  PickTitle.SetText("Choose where to place the " + What);
  ConfirmTitle.SetText("Place the " + What + " here?");
  Known = false;
  Show(Step::PickSpot);
}

void SettlementPrompt::Show(Step Next) {
  Shown = Next;
  Apply();
}

void SettlementPrompt::ShowSurvey(const PlacementSurveyEvent& Survey) {
  Known = true;
  Valid = Survey.Valid();
  Bad.SetText(ProblemText(Survey));
  Good.SetText(Survey.Cost > 0
                   ? "Can be placed here for " + std::to_string(Survey.Cost)
                   : "Can be placed here");

  const auto Same = std::find_if(
      Tables.begin(), Tables.end(),
      [&Survey](const auto& Each) { return Each->Lists(Survey.Resources); });
  Listed = static_cast<std::size_t>(Same - Tables.begin());
  if (Same != Tables.end()) {
    (*Same)->Update(Survey.Resources);
  } else if (!Survey.Resources.empty()) {
    Tables.push_back(std::make_unique<ResourceTable>(
        "settlement_resources_" + std::to_string(Tables.size()),
        Survey.Resources, Thread));
  }
  Apply();
}

void SettlementPrompt::Apply() {
  const bool Open = Shown != Step::Hidden;
  const bool Picking = Shown == Step::PickSpot;
  const bool Asking = Shown == Step::Confirm;
  PickTitle.ChangeVisibility(Picking);
  PickHint.ChangeVisibility(Picking);
  ConfirmTitle.ChangeVisibility(Asking);
  Confirm.ChangeVisibility(Asking);
  Cancel.ChangeVisibility(Asking);
  Good.ChangeVisibility(Open && Known && Valid);
  Bad.ChangeVisibility(Open && Known && !Valid);
  Box.ChangeVisibility(Open);

  for (std::size_t i = 0; i < Tables.size(); ++i) {
    Tables[i]->ChangeVisibility(Open && Known && i == Listed);
  }
}
