// Copyright (c) 2026 Henry Frodsham
#include "ui/VillagePrompt.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "ui/InteractionWheelCallbackCommands.h"

namespace {
// centred on the viewport, in its 0-1 space, as the city naming prompt is
constexpr float kPickWidth = 0.2f;
constexpr float kTitleY = 0.41f;
constexpr float kPickY = 0.46f;
constexpr float kButtonY = 0.53f;
constexpr float kButtonGap = 0.05f;

std::vector<std::string> Labels(const std::vector<VillageChoice>& Choices) {
  std::vector<std::string> Out;
  for (const VillageChoice& Choice : Choices) Out.push_back(Choice.Label);
  return Out;
}
}  // namespace

VillagePrompt::VillagePrompt(InputTranslator* Device, EventQueue* Inbox,
                             int ThreadId, std::vector<VillageChoice> Choices)
    : Options(std::move(Choices)),
      Title("village_title", "Found a village", {0.5f, kTitleY}, ThreadId),
      Pick("village_pick", Labels(Options),
           {0.5f - kPickWidth * 0.5f, kPickY}, kPickWidth,
           Device->ManagedDevice, nullptr, Inbox, ThreadId),
      Ok("village_ok", "OK", {0.5f - kButtonGap, kButtonY},
         Device->ManagedDevice,
         [](EventQueue& Queue, float, float) {
           Queue.Enqueue(VillageConfirmedCommand{});
         },
         Inbox, ThreadId),
      CancelButton(
          "village_cancel", "CANCEL", {0.5f + kButtonGap, kButtonY},
          Device->ManagedDevice,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(VillageCancelledCommand{});
          },
          Inbox, ThreadId),
      Box("village_box",
          std::vector<const UIElement*>{&Title, &Pick, &Ok, &CancelButton},
          ThreadId) {
  Show(false);
}

std::vector<bool> VillagePrompt::AllowedOn(BiomeType Biome) const {
  std::vector<bool> Out;
  for (const VillageChoice& Choice : Options) {
    Out.push_back(std::find(Choice.Biomes.begin(), Choice.Biomes.end(),
                            Biome) != Choice.Biomes.end());
  }
  return Out;
}

bool VillagePrompt::Open(const Vec3& Position, BiomeType Biome) {
  Allowed = AllowedOn(Biome);
  if (std::find(Allowed.begin(), Allowed.end(), true) == Allowed.end()) {
    return false;
  }
  Pending = Position;
  Pick.Restrict(Allowed);
  Show(true);
  return true;
}

std::optional<FoundVillageCommand> VillagePrompt::Confirm(int PlayerId) {
  if (!Pending) return std::nullopt;
  const std::size_t Chosen = Pick.GetChosen();
  const Vec3 At = *Pending;
  Pending.reset();
  Show(false);
  if (Chosen >= Options.size() || !Allowed[Chosen]) return std::nullopt;
  return FoundVillageCommand(PlayerId, At, Options[Chosen].Name);
}

bool VillagePrompt::Cancel() {
  if (!Pending) return false;
  Pending.reset();
  Show(false);
  return true;
}

void VillagePrompt::Show(bool Visible) {
  Title.ChangeVisibility(Visible);
  Pick.ChangeVisibility(Visible);
  Ok.ChangeVisibility(Visible);
  CancelButton.ChangeVisibility(Visible);
  Box.ChangeVisibility(Visible);
}
