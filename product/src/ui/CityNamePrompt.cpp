// Copyright (c) 2026 Henry Frodsham
#include "ui/CityNamePrompt.h"

#include <string>
#include <utility>
#include <vector>

#include "sim/CityComponents.h"
#include "ui/InteractionWheelCallbackCommands.h"

namespace {
// centred on the viewport, in its 0-1 space
constexpr float kEntryWidth = 0.2f;
constexpr float kTitleY = 0.41f;
constexpr float kEntryTop = 0.44f;
constexpr float kButtonY = 0.53f;
constexpr float kButtonGap = 0.05f;

void Confirmed(EventQueue& Queue) { Queue.Enqueue(CityNameConfirmedCommand{}); }
}  // namespace

CityNamePrompt::CityNamePrompt(InputTranslator* Translator, EventQueue* Inbox,
                               int ThreadId)
    : Typist(Translator),
      Title("city_name_title", "Name this city", {0.5f, kTitleY}, ThreadId),
      NameEntry(
          "city_name_entry", {0.5f - kEntryWidth * 0.5f, kEntryTop},
          kEntryWidth, Translator->ManagedDevice, nullptr, Inbox, ThreadId,
          "", kMaxCityNameLength, false,
          [](EventQueue& Queue, const std::string&) { Confirmed(Queue); }),
      Ok("city_name_ok", "OK", {0.5f - kButtonGap, kButtonY},
         Translator->ManagedDevice,
         [](EventQueue& Queue, float, float) { Confirmed(Queue); }, Inbox,
         ThreadId),
      CancelButton(
          "city_name_cancel", "CANCEL", {0.5f + kButtonGap, kButtonY},
          Translator->ManagedDevice,
          [](EventQueue& Queue, float, float) {
            Queue.Enqueue(CityNameCancelledCommand{});
          },
          Inbox, ThreadId),
      Box("city_name_box",
          std::vector<const UIElement*>{&Title, &NameEntry, &Ok,
                                        &CancelButton},
          ThreadId) {
  Show(false);
}

void CityNamePrompt::Open(SpawnBlueprintCommand City,
                          std::string DefaultName) {
  Pending = std::move(City);
  Default = std::move(DefaultName);
  NameEntry.SetText("");
  Show(true);
  NameEntry.Focus();
}

std::optional<SpawnBlueprintCommand> CityNamePrompt::Confirm() {
  if (!Pending) {
    return std::nullopt;
  }
  std::optional<SpawnBlueprintCommand> Named = std::move(Pending);
  Pending.reset();
  Named->Name = CleanCityName(NameEntry.GetText());
  if (Named->Name.empty()) {
    Named->Name = Default;
  }
  Show(false);
  return Named;
}

bool CityNamePrompt::Cancel() {
  if (!Pending) {
    return false;
  }
  Pending.reset();
  Show(false);
  return true;
}

void CityNamePrompt::Show(bool Visible) {
  Title.ChangeVisibility(Visible);
  NameEntry.ChangeVisibility(Visible);
  Ok.ChangeVisibility(Visible);
  CancelButton.ChangeVisibility(Visible);
  Box.ChangeVisibility(Visible);
  Typist->SetTextCapture(Visible);
}
