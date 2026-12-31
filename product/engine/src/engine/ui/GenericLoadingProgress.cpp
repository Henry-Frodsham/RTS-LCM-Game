// Copyright (c) 2026 Henry Frodsham
#include "engine/ui/GenericLoadingProgress.h"

#include <algorithm>
#include <string>
#include <vector>

#include "engine/ui/OverlayName.h"
#include "engine/ui/UiStyle.h"

GenericLoadingProgress::GenericLoadingProgress(
    std::string BarName, std::vector<float> Position,
    std::vector<float> Dimensions, InputDevice* DeviceToAttachTo,
    int ThreadId) {
  const std::string Suffix = "_" + std::to_string(ThreadId);

  TrackName = BarName + Suffix;
  FillName = BarName + "_fill" + Suffix;
  OverlayName = PlayerOverlayName(ThreadId);

  if (Position.size() >= 2) {
    Pos = Position;
  }
  if (Dimensions.size() >= 2) {
    Size = Dimensions;
  }

  RenderSystem& RS = RenderSystem::GetInstance();

  RS.RenderQueue->Enqueue(CreateOverlayEvent(OverlayName, DeviceToAttachTo));

  const UiStyle& Style = UiStyle::Game();
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      Pos, Size, TrackName, Style.ProgressBackdropColour, OverlayName, true));

  // drawn only inside the track's border, however far it reaches
  RS.RenderQueue->Enqueue(OverlayAddBoxToPanelEvent(
      TrackName, FillName, Style.ProgressFillColour, {0.f, 0.f},
      {0.f, Size[1]}));
}

void GenericLoadingProgress::ChangeVisibility(bool Visible) {
  RenderSystem& RS = RenderSystem::GetInstance();

  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, TrackName, Visible));

  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, FillName, Visible));
}

void GenericLoadingProgress::SetProgress(float Fraction) {
  const float Clamped = std::clamp(Fraction, 0.f, 1.f);

  // set every frame while a world loads, and most frames it hasn't moved
  if (Progress.exchange(Clamped, std::memory_order_relaxed) == Clamped) {
    return;
  }
  PushFill(Clamped);
}

float GenericLoadingProgress::GetProgress() const {
  return Progress.load(std::memory_order_relaxed);
}

void GenericLoadingProgress::PushFill(float Fraction) const {
  RenderSystem& RS = RenderSystem::GetInstance();

  RS.RenderQueue->Enqueue(OverlayEditPanelEvent(FillName, OverlayName,
                                                {Fraction * Size[0], Size[1]},
                                                {-1.f, -1.f}, "USE_OLD"));
}
