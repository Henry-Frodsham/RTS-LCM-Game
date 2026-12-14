// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <optional>
#include <string>

#include "core/EventQueue.h"
#include "input/InputTranslator.h"
#include "sim/WorldEvent.h"
#include "ui/GenericButton.h"
#include "ui/UIGroupedBoundBox.h"
#include "ui/UILabel.h"
#include "ui/UITextEntry.h"

// "name this city": asked when a player founds a city from the interaction
// wheel, before the city is sent to the simulation. the name box is focused
// as it opens; enter or OK confirms the name, and CANCEL drops the city.
// OK with nothing typed takes the default name, so a pad, which can't type,
// can still found one.
//
// the buttons and enter are pressed on the main thread, and reach the
// instance's inbox as CityNameConfirmedCommand / CityNameCancelledCommand.
// while open, the keyboard types the name rather than pressing its bindings
class CityNamePrompt {
 public:
  CityNamePrompt(InputTranslator* Typist, EventQueue* Inbox, int ThreadId);

  // asks for the name of the city Pending founds, called DefaultName if
  // nothing is typed. one already waiting for its name is replaced
  void Open(SpawnBlueprintCommand Pending, std::string DefaultName);

  // the waiting city named as typed, cleaned (CleanCityName), and the prompt
  // closed. none if no city was waiting
  std::optional<SpawnBlueprintCommand> Confirm();

  // drops the waiting city and closes. false if none was waiting
  bool Cancel();

  bool IsOpen() const { return Pending.has_value(); }

 private:
  void Show(bool Visible);

  InputTranslator* Typist;
  UILabel Title;
  UITextEntry NameEntry;
  GenericButton Ok;
  GenericButton CancelButton;
  UIGroupedBoundBox Box;

  std::optional<SpawnBlueprintCommand> Pending;
  std::string Default;
};
