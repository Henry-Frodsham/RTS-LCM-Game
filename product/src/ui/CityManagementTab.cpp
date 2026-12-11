// Copyright (c) 2026 Henry Frodsham
#include "ui/CityManagementTab.h"

#include <optional>
#include <string>
#include <utility>

#include "render/RenderSystem.h"
#include "ui/UiStyle.h"

namespace {
// the panel's top left and size, in the viewport's 0-1 space
constexpr float kLeft = 0.01f;
constexpr float kTop = 0.15f;
constexpr float kWidth = 0.22f;
constexpr float kHeight = 0.6f;
// the header's clearance from the panel's edges, and the name's from the
// header's, across and down
constexpr float kHeaderInsetX = 0.01f;
constexpr float kHeaderInsetY = 0.015f;
constexpr float kTitleInsetX = 0.008f;
constexpr float kTitleInsetY = 0.012f;
}  // namespace

CityManagementTab::CityManagementTab(int ThreadId)
    : Panel("city_tab_panel", {kLeft, kTop}, {kWidth, kHeight}, ThreadId),
      OverlayName("UI_Overlay_" + std::to_string(ThreadId)),
      HeaderName("city_tab_header_" + std::to_string(ThreadId)),
      TitleName("city_tab_title_" + std::to_string(ThreadId)) {
  const UiStyle& Style = UiStyle::Game();
  const float HeaderWidth = kWidth - 2.f * kHeaderInsetX;
  const float HeaderHeight = Style.TextHeight + 2.f * kTitleInsetY;
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      {kLeft + kHeaderInsetX, kTop + kHeaderInsetY},
      {HeaderWidth, HeaderHeight}, HeaderName, Style.GroupColour(0),
      OverlayName, true));
  // centred text stands either side of its Left, the header's middle
  OverlayAddTextToPanelEvent Title(
      HeaderName, TitleName, "", "WHITE", {HeaderWidth * 0.5f, kTitleInsetY},
      {HeaderWidth - 2.f * kTitleInsetX, Style.TextHeight});
  Title.Centred = true;
  Title.Ellipsis = true;
  RS.RenderQueue->Enqueue(std::move(Title));
  Show(false);
}

void CityManagementTab::ShowFor(const std::optional<std::string>& City) {
  if (!City) {
    if (Open) Show(false);
    return;
  }
  if (*City != ShownTitle) {
    RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditTextEvent(
        TitleName, OverlayName, {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD", *City));
    ShownTitle = *City;
  }
  if (!Open) Show(true);
}

void CityManagementTab::Show(bool Visible) {
  Panel.ChangeVisibility(Visible);
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, HeaderName, Visible));
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, TitleName, Visible));
  Open = Visible;
}
