// Copyright (c) 2026 Henry Frodsham
#include "engine/ui/UILabel.h"

#include <string>
#include <utility>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayName.h"
#include "engine/ui/UiStyle.h"

namespace {
// fully see through: a label is only its text
constexpr char kClear[] = "#00000000";
}  // namespace

UILabel::UILabel(std::string LabelName, std::string Text,
                 std::vector<float> Position, int ThreadId, float AnchorX,
                 std::string TextColour)
    : Anchor(AnchorX) {
  const std::string Suffix = "_" + std::to_string(ThreadId);
  BoxName = LabelName + Suffix;
  TextName = LabelName + "_text" + Suffix;
  OverlayName = PlayerOverlayName(ThreadId);
  if (Position.size() >= 2) {
    Centre = std::move(Position);
  }

  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(CreateOverlayEvent(OverlayName));
  RS.RenderQueue->Enqueue(
      OverlayAddBoxEvent(Centre, {0.f, 0.f}, BoxName, kClear, OverlayName));
  RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent{
      BoxName, TextName, std::move(Text), "WHITE", {0.f, 0.f}, {1.f, 1.f}});
  // WHITE is the style's own text colour
  if (TextColour != "WHITE") SetColour(TextColour);
  FitToText();
}

void UILabel::ChangeVisibility(bool Visible) {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, BoxName, Visible));
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, TextName, Visible));
}

void UILabel::SetText(std::string NewText) const {
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditTextEvent(
      TextName, OverlayName, {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD",
      std::move(NewText)));
  FitToText();
}

void UILabel::SetColour(const std::string& Colour) const {
  OverlayEditTextEvent Coloured(TextName, OverlayName);
  Coloured.NewTextColour = Colour == "WHITE" ? "" : Colour;
  RenderSystem::GetInstance().RenderQueue->Enqueue(std::move(Coloured));
}

void UILabel::MoveTo(std::vector<float> Position) {
  if (Position.size() < 2 || Position == Centre) {
    return;
  }
  Centre = std::move(Position);
  FitToText();
}

void UILabel::FitToText() const {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayFitPanelToTextEvent(
      BoxName, TextName, OverlayName, Centre,
      {Style.ButtonPaddingX, Style.ButtonPaddingY}, Anchor));
}
