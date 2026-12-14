// Copyright (c) 2026 Henry Frodsham
#include "ui/UIBackdrop.h"

#include <string>
#include <utility>
#include <vector>

#include "render/RenderSystem.h"
#include "ui/UiStyle.h"

namespace {
// a title's top, in from the backdrop's, and its clearance from the sides
constexpr float kTitleInsetX = 0.012f;
constexpr float kTitleInsetY = 0.018f;
}  // namespace

UIBackdrop::UIBackdrop(std::string BackdropName, std::vector<float> TopLeft,
                       std::vector<float> Size, int ThreadId,
                       std::string Title, int Depth)
    : BoxName(BackdropName + "_" + std::to_string(ThreadId)),
      OverlayName("UI_Overlay_" + std::to_string(ThreadId)),
      Depth(Depth) {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(CreateOverlayEvent(OverlayName));
  const float Width = Size[0];
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      std::move(TopLeft), std::move(Size), BoxName,
      UiStyle::Game().PopupColour, OverlayName, true, kLayer));
  if (Title.empty()) return;
  TitleName = BackdropName + "_title_" + std::to_string(ThreadId);
  // centred text stands either side of its Left
  OverlayAddTextToPanelEvent Text(
      BoxName, TitleName, std::move(Title), "WHITE",
      {Width * 0.5f, kTitleInsetY},
      {Width - 2.f * kTitleInsetX, UiStyle::Game().TextHeight});
  Text.Centred = true;
  RS.RenderQueue->Enqueue(std::move(Text));
}

void UIBackdrop::Carry(std::vector<std::string> Members) const {
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      OverlayWindowEvent(BoxName, OverlayName, std::move(Members), Depth));
}

void UIBackdrop::SetTitle(const std::string& Title) const {
  if (TitleName.empty()) return;
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditTextEvent(
      TitleName, OverlayName, {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD", Title));
}

void UIBackdrop::ChangeVisibility(bool Visible) {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, BoxName, Visible));
  if (!TitleName.empty()) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(OverlayName, TitleName, Visible));
  }
}
