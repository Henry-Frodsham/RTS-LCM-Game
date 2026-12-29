// Copyright (c) 2026 Henry Frodsham
#include "ui/SettlementPrompt.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include "sim/Deposits.h"
#include "ui/InteractionWheelCallbackCommands.h"
#include "ui/UiStyle.h"

namespace {
// centred across the viewport, below the top bar, in its 0-1 space
constexpr float kCentreX = 0.5f;
constexpr float kTitleY = kTopBarHeight + 0.05f;
constexpr float kStatusY = kTitleY + 0.035f;
constexpr float kHintY = kStatusY + 0.035f;
constexpr float kButtonY = kStatusY + 0.05f;
constexpr float kButtonGap = 0.07f;
// the details' lines, which end at the right and grow leftwards
constexpr float kDetailsRight = 0.98f;
constexpr float kLineHeight = 0.03f;
constexpr char kHintColour[] = "#A0A0A0";
constexpr char kGoodColour[] = "#40D060";
constexpr char kBadColour[] = "#FF5040";
// the richness, in percent, a resource is fully red at or below and fully
// green at or above. ordinary ground, between them, is yellow
constexpr int32_t kPoorRichness = 50;
constexpr int32_t kRichRichness = 180;

UILabel Detail(const std::string& Name, int Line, int ThreadId,
               const std::string& Colour = "WHITE") {
  return UILabel(Name, "",
                 {kDetailsRight, kTitleY + kLineHeight * Line}, ThreadId, 1.f,
                 Colour);
}

template <std::size_t... Lines>
std::array<UILabel, sizeof...(Lines)> ResourceLabels(
    int ThreadId, std::index_sequence<Lines...>) {
  return {Detail("settlement_resource_" + std::to_string(Lines),
                 static_cast<int>(Lines) + 2, ThreadId)...};
}

std::vector<const UIElement*> DetailMembers(
    const UILabel& Ground, const UILabel& Title,
    const std::array<UILabel, SettlementPrompt::kResourceLines>& Resources) {
  std::vector<const UIElement*> Members = {&Ground, &Title};
  for (const UILabel& Each : Resources) Members.push_back(&Each);
  return Members;
}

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

std::string ResourceText(const PlacementResource& Resource) {
  if (Resource.Levels <= 0) return Resource.Goods;
  return Resource.Goods + ": " + std::to_string(Resource.Levels) +
         (Resource.Levels == 1 ? " level" : " levels") + " at " +
         std::to_string(Resource.Richness) + "%";
}

// a resource with no levels, a village's, shows no richness to colour
std::string ResourceColour(const PlacementResource& Resource) {
  if (Resource.Levels <= 0) return "WHITE";
  constexpr int kFull = 255;
  constexpr int kLeast = 64;
  const int32_t Richness =
      std::clamp(Resource.Richness, kPoorRichness, kRichRichness);
  int Red = kFull;
  int Green = kFull;
  if (Richness < kNeutralRichness) {
    Green = kLeast + (kFull - kLeast) * (Richness - kPoorRichness) /
                         (kNeutralRichness - kPoorRichness);
  } else {
    Red = kFull - (kFull - kLeast) * (Richness - kNeutralRichness) /
                      (kRichRichness - kNeutralRichness);
  }
  char Hex[8];
  std::snprintf(Hex, sizeof(Hex), "#%02X%02X%02X", Red, Green, kLeast);
  return Hex;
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
      Ground(Detail("settlement_ground", 0, ThreadId)),
      ResourceTitle(
          Detail("settlement_resource_title", 1, ThreadId, kHintColour)),
      Resources(ResourceLabels(ThreadId,
                               std::make_index_sequence<kResourceLines>())),
      DetailsBox("settlement_details_box",
                 DetailMembers(Ground, ResourceTitle, Resources), ThreadId) {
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
  std::string Where = BiomeName(Survey.Biome);
  if (Survey.Biome != BiomeType::Ocean) {
    Where += Survey.Coast ? ", coastal" : ", inland";
  }
  Ground.SetText(Where);

  const std::size_t Count = Survey.Resources.size();
  ResourceTitle.SetText(Count > 0 ? "Resources" : "No resources");
  Listed = std::min(Count, kResourceLines);
  for (std::size_t i = 0; i < Listed; ++i) {
    const bool More = i + 1 == kResourceLines && Count > kResourceLines;
    Resources[i].SetText(More ? "and " + std::to_string(Count - i) + " more"
                              : ResourceText(Survey.Resources[i]));
    Resources[i].SetColour(More ? "WHITE"
                                : ResourceColour(Survey.Resources[i]));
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

  const bool Details = Open && Known;
  Ground.ChangeVisibility(Details);
  ResourceTitle.ChangeVisibility(Details);
  for (std::size_t i = 0; i < kResourceLines; ++i) {
    Resources[i].ChangeVisibility(Details && i < Listed);
  }
  DetailsBox.ChangeVisibility(Details);
}
