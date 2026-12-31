// Copyright (c) 2026 Henry Frodsham
#include "engine/ui/UICheckbox.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayName.h"
#include "engine/ui/UiStyle.h"

namespace {
// the tick a checked box holds
constexpr char kTick[] = "\xE2\x9C\x93";
}  // namespace

UICheckbox::UICheckbox(std::string CheckboxName, std::vector<float> Position,
                       InputDevice* DeviceToRespondTo,
                       std::function<void(EventQueue&, bool)> OnFlip,
                       EventQueue* QueueForCallback, int ThreadId, bool Checked)
    : State(std::make_shared<CheckboxState>()) {
  const std::string Suffix = "_" + std::to_string(ThreadId);
  State->Overlay = PlayerOverlayName(ThreadId);
  State->Box = CheckboxName + Suffix;
  State->Tick = CheckboxName + "_tick" + Suffix;
  State->Position =
      Position.size() >= 2 ? Position : std::vector<float>{0.f, 0.f};
  State->Checked = Checked;

  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(
      CreateOverlayEvent(State->Overlay, DeviceToRespondTo));
  // the box starts empty: ShowTick fits it round its tick, or its minimum
  // square when there is none
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent(
      State->Position, {0.f, 0.f}, State->Box, UiStyle::Game().ButtonColour,
      State->Overlay, true));
  RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent{
      State->Box, State->Tick, "", "WHITE", {0.f, 0.f}, {1.f, 1.f}});
  std::weak_ptr<CheckboxState> Weak = State;
  RS.RenderQueue->Enqueue(RegisterOnPressCallBackEvent(
      State->Overlay, State->Box,
      [Weak, OnFlip](EventQueue& Queue, float, float) {
        std::shared_ptr<CheckboxState> Shared = Weak.lock();
        if (!Shared) {
          return;
        }
        const bool Now = !Shared->Checked.load();
        Shared->Checked = Now;
        ShowTick(*Shared);
        if (OnFlip) OnFlip(Queue, Now);
      },
      QueueForCallback));
  ShowTick(*State);
}

void UICheckbox::ChangeVisibility(bool Visible) {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(State->Overlay, State->Box, Visible));
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(State->Overlay, State->Tick, Visible));
}

bool UICheckbox::IsChecked() const { return State->Checked; }

void UICheckbox::SetChecked(bool Checked) {
  if (State->Checked.exchange(Checked) != Checked) {
    ShowTick(*State);
  }
}

// rewrites the tick and fits the box round it, square either way: the fit
// makes both sides the longer of width and height, and the same few viewport
// heights of clear all round keeps the tick centred in it
void UICheckbox::ShowTick(const CheckboxState& Shared) {
  const UiStyle& Style = UiStyle::Game();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(OverlayEditTextEvent(
      Shared.Tick, Shared.Overlay, {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD",
      Shared.Checked ? kTick : ""));
  RS.RenderQueue->Enqueue(OverlayFitPanelToTextEvent(
      Shared.Box, Shared.Tick, Shared.Overlay, Shared.Position,
      {Style.ButtonPaddingY, Style.ButtonPaddingY}, 0.f, Style.TextHeight,
      true));
}
