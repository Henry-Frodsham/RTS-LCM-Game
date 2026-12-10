// Copyright (c) 2026 Henry Frodsham
#include "ui/UIBackdrop.h"

#include <string>
#include <utility>
#include <vector>

#include "render/RenderSystem.h"
#include "ui/UiStyle.h"

UIBackdrop::UIBackdrop(std::string BackdropName, std::vector<float> TopLeft,
                       std::vector<float> Size, int ThreadId)
    : BoxName(BackdropName + "_" + std::to_string(ThreadId)),
      OverlayName("UI_Overlay_" + std::to_string(ThreadId)) {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(CreateOverlayEvent(OverlayName));
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      std::move(TopLeft), std::move(Size), BoxName,
      UiStyle::Game().PopupColour, OverlayName, true, kLayer));
}

void UIBackdrop::ChangeVisibility(bool Visible) {
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, BoxName, Visible));
}
