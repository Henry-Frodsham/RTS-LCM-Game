// Copyright (c) 2026 Henry Frodsham
#include "ui/RoadPrompt.h"

#include <string>
#include <vector>

#include "ui/InteractionWheelCallbackCommands.h"
#include "ui/ScreenLayout.h"

namespace {
// centred across the viewport, below the top bar, in its 0-1 space
constexpr float kCentreX = 0.5f;
constexpr float kTitleY = kTopBarHeight + 0.05f;
constexpr float kHintY = kTitleY + 0.035f;
constexpr float kPriceY = kHintY + 0.03f;
constexpr float kButtonY = kPriceY + 0.045f;
constexpr float kButtonGap = 0.07f;
constexpr char kHintColour[] = "#A0A0A0";
}  // namespace

RoadPrompt::RoadPrompt(InputTranslator* Translator, EventQueue* Inbox,
                       int ThreadId)
    : EndTitle("road_end_title", "Confirm road end", {kCentreX, kTitleY},
               ThreadId),
      EndHint("road_end_hint", "Press the interaction wheel bind to cancel",
              {kCentreX, kHintY}, ThreadId, 0.5f, kHintColour),
      EndPrice("road_end_price", "", {kCentreX, kPriceY}, ThreadId),
      EndBox("road_end_box",
             std::vector<const UIElement*>{&EndTitle, &EndHint, &EndPrice},
             ThreadId),
      BuildTitle("road_build_title", "Build road?", {kCentreX, kTitleY},
                 ThreadId),
      BuildPrice("road_build_price", "", {kCentreX, kHintY}, ThreadId),
      Confirm("road_build_confirm", "CONFIRM",
              {kCentreX - kButtonGap, kButtonY}, Translator->ManagedDevice,
              [](EventQueue& Queue, float, float) {
                Queue.Enqueue(RoadBuildConfirmedCommand{});
              },
              Inbox, ThreadId),
      Cancel("road_build_cancel", "CANCEL", {kCentreX + kButtonGap, kButtonY},
             Translator->ManagedDevice,
             [](EventQueue& Queue, float, float) {
               Queue.Enqueue(RoadBuildCancelledCommand{});
             },
             Inbox, ThreadId),
      BuildBox("road_build_box",
               std::vector<const UIElement*>{&BuildTitle, &BuildPrice,
                                             &Confirm, &Cancel},
               ThreadId) {
  Apply();
}

void RoadPrompt::Show(Step Next) {
  Shown = Next;
  Apply();
}

void RoadPrompt::ShowQuote(const RoadQuoteEvent& Quote) {
  std::string Text;
  if (Quote.Valid) {
    Text = Quote.Nothing ? "Already built"
                         : "Cost: " + std::to_string(Quote.Price) +
                               (Quote.Affordable ? "" : " (not enough money)");
  }
  EndPrice.SetText(Text);
  BuildPrice.SetText(Text);
}

void RoadPrompt::Apply() {
  const bool End = Shown == Step::ConfirmEnd;
  EndTitle.ChangeVisibility(End);
  EndHint.ChangeVisibility(End);
  EndPrice.ChangeVisibility(End);
  EndBox.ChangeVisibility(End);

  const bool Build = Shown == Step::BuildRoad;
  BuildTitle.ChangeVisibility(Build);
  BuildPrice.ChangeVisibility(Build);
  Confirm.ChangeVisibility(Build);
  Cancel.ChangeVisibility(Build);
  BuildBox.ChangeVisibility(Build);
}
