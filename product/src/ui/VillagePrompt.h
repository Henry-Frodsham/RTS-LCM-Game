// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <optional>
#include <string>
#include <vector>

#include "engine/core/EventQueue.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/UIDropdown.h"
#include "engine/ui/UIGroupedBoundBox.h"
#include "engine/ui/UILabel.h"
#include "input/InputTranslator.h"
#include "sim/WheelOption.h"
#include "sim/WorldEvent.h"

// "found a village": asked when a player presses VILLAGE on the interaction
// wheel, before the village is sent to the simulation. a drop down lists the
// specialisations the ground clicked allows (VillageChoice::Biomes); OK
// founds it with the one chosen and CANCEL drops it.
//
// the buttons are pressed on the main thread, and reach the instance's inbox
// as VillageConfirmedCommand / VillageCancelledCommand
class VillagePrompt {
 public:
  VillagePrompt(InputTranslator* Device, EventQueue* Inbox, int ThreadId,
                std::vector<VillageChoice> Choices);

  // the specialisations, of those it was made with, that may stand on Biome,
  // by index
  std::vector<bool> AllowedOn(BiomeType Biome) const;

  // asks which specialisation a village at Position, on Biome, takes. false,
  // opening nothing, when none may stand there. one already waiting is
  // replaced
  bool Open(const Vec3& Position, BiomeType Biome);

  // the waiting village, founded by PlayerId with the specialisation chosen,
  // and the prompt closed. none if no village was waiting
  std::optional<FoundVillageCommand> Confirm(int PlayerId);

  // drops the waiting village and closes. false if none was waiting
  bool Cancel();

  bool IsOpen() const { return Pending.has_value(); }
  const std::vector<VillageChoice>& Choices() const { return Options; }

 private:
  void Show(bool Visible);

  std::vector<VillageChoice> Options;
  std::vector<bool> Allowed;
  UILabel Title;
  UIDropdown Pick;
  GenericButton Ok;
  GenericButton CancelButton;
  UIGroupedBoundBox Box;

  std::optional<Vec3> Pending;
};
