// Copyright (c) 2025 Henry Frodsham
#include "engine/ui/GenericButton.h"

#include <string>
#include <utility>
#include <vector>

#include "engine/ui/OverlayName.h"
#include "engine/ui/UiStyle.h"

// generic button class
// helper class that automatically defines a button with a specified behaviour
GenericButton::GenericButton(
    std::string ButtonName, std::string ButtonText, std::vector<float> Position,
    InputDevice* DeviceToRespondTo,
    std::function<void(EventQueue&, float, float)> PressCallback,
    EventQueue* QueueForCallback, int ThreadID, float Anchor,
    float PaddingY, int Layer, float MinimumWidth)
    : AnchorX(Anchor),
      PadY(PaddingY >= 0.f ? PaddingY : UiStyle::Game().ButtonPaddingY),
      MinWidth(MinimumWidth) {
  const std::string Suffix = "_" + std::to_string(ThreadID);

  BoxName = ButtonName + Suffix;
  TextName = ButtonName + "_text" + Suffix;
  OverlayName = PlayerOverlayName(ThreadID);

  if (Position.size() >= 2) {
    Centre = Position;
  }

  RenderSystem& RS = RenderSystem::GetInstance();

  RS.RenderQueue->Enqueue(CreateOverlayEvent(OverlayName, DeviceToRespondTo));

  // the box starts empty because only the render side can measure the caption
  // it has to wrap around - FitToText gives it its real size and position
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      Centre, {0.f, 0.f}, BoxName, UiStyle::Game().ButtonColour, OverlayName,
      true, Layer));

  RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent{
      BoxName, TextName, ButtonText, "WHITE", {0.f, 0.f}, {1.f, 1.f}});

  RS.RenderQueue->Enqueue(RegisterOnPressCallBackEvent(
      OverlayName, BoxName, std::move(PressCallback), QueueForCallback));

  FitToText();
}

void GenericButton::ChangeVisibility(bool Visible) {
  RenderSystem& RS = RenderSystem::GetInstance();

  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, BoxName, Visible));

  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, TextName, Visible));
}

void GenericButton::SetText(std::string NewText) const {
  RenderSystem& RS = RenderSystem::GetInstance();

  RS.RenderQueue->Enqueue(OverlayEditTextEvent(TextName, OverlayName,
                                               {-1.f, -1.f}, {-1.f, -1.f},
                                               "USE_OLD", std::move(NewText)));

  // the old caption is what the box was sized around, so it has to be fitted
  // again rather than left wrapping text that is no longer there
  FitToText();
}

void GenericButton::SetColour(const std::string& Material) const {
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditPanelEvent(
      BoxName, OverlayName, {-1.f, -1.f}, {-1.f, -1.f}, Material));
}

// the render side keeps the fit and redoes it when the viewport changes size
void GenericButton::MaintainScaling() {}

void GenericButton::FitToText() const {
  RenderSystem& RS = RenderSystem::GetInstance();

  const UiStyle& Style = UiStyle::Game();
  RS.RenderQueue->Enqueue(OverlayFitPanelToTextEvent(
      BoxName, TextName, OverlayName, Centre,
      {Style.ButtonPaddingX, PadY}, AnchorX, MinWidth));
}
