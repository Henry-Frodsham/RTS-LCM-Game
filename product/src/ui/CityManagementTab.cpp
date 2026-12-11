// Copyright (c) 2026 Henry Frodsham
#include "ui/CityManagementTab.h"

#include <optional>
#include <string>

namespace {
// the panel's top left and size, and where its heading starts, in the
// viewport's 0-1 space
constexpr float kLeft = 0.01f;
constexpr float kTop = 0.15f;
constexpr float kWidth = 0.22f;
constexpr float kHeight = 0.6f;
constexpr float kTitleInset = 0.01f;
constexpr float kTitleY = kTop + 0.03f;
}  // namespace

CityManagementTab::CityManagementTab(int ThreadId)
    : Panel("city_tab_panel", {kLeft, kTop}, {kWidth, kHeight}, ThreadId),
      Title("city_tab_title", "", {kLeft + kTitleInset, kTitleY}, ThreadId,
            0.f) {
  Panel.ChangeVisibility(false);
  Title.ChangeVisibility(false);
}

void CityManagementTab::ShowFor(const std::optional<std::string>& City) {
  if (!City) {
    if (Open) {
      Panel.ChangeVisibility(false);
      Title.ChangeVisibility(false);
      Open = false;
    }
    return;
  }
  const std::string Heading = "Manage " + *City;
  if (Heading != ShownHeading) {
    Title.SetText(Heading);
    ShownHeading = Heading;
  }
  if (!Open) {
    Panel.ChangeVisibility(true);
    Title.ChangeVisibility(true);
    Open = true;
  }
}
