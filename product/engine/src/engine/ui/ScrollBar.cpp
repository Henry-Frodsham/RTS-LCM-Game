// Copyright (c) 2026 Henry Frodsham
#include "engine/ui/ScrollBar.h"

#include <string>
#include <utility>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayName.h"
#include "engine/ui/UiStyle.h"

ScrollBar::ScrollBar(const std::string& Name, std::vector<float> Position,
                     std::vector<float> Size, int ThreadId)
    : OverlayName(PlayerOverlayName(ThreadId)),
      TrackName(Name + "_" + std::to_string(ThreadId)),
      ThumbName(Name + "_thumb_" + std::to_string(ThreadId)),
      Size(std::move(Size)) {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(std::move(Position), this->Size,
                                             TrackName,
                                             Style.ProgressBackdropColour,
                                             OverlayName, true));
  RS.RenderQueue->Enqueue(OverlayAddBoxToPanelEvent(
      TrackName, ThumbName, Style.ProgressFillColour, {0.f, 0.f}, this->Size));
}

void ScrollBar::ChangeVisibility(bool Visible) const {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, TrackName, Visible));
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, ThumbName, Visible));
}

void ScrollBar::Show(std::size_t First, std::size_t Shown,
                     std::size_t Total) const {
  // a list that all fits fills the track
  const float Lines = static_cast<float>(Total > Shown ? Total : Shown);
  const float Height =
      Lines > 0.f ? Size[1] * static_cast<float>(Shown) / Lines : Size[1];
  const float Top =
      Lines > 0.f ? Size[1] * static_cast<float>(First) / Lines : 0.f;
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditPanelEvent(
      ThumbName, OverlayName, {Size[0], Height}, {0.f, Top}));
}
