// Copyright (c) 2026 Henry Frodsham
#include "ui/UIDropdown.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "render/RenderSystem.h"
#include "ui/UiStyle.h"

namespace {
// a little triangle after the choice, pointing down at where the list opens
constexpr char kOpener[] = " \xE2\x96\xBE";
constexpr char kClear[] = "#00000000";

std::string TextOf(const std::string& Box) { return Box + "_text"; }

// fits Box round its caption, Row rows under Position
void Fit(const std::string& Box, const std::string& Overlay,
         const std::vector<float>& Position, float Width, size_t Row) {
  const UiStyle& Style = UiStyle::Game();
  const float RowHeight = Style.TextHeight + Style.ButtonPaddingY * 2.f;
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayFitPanelToTextEvent(
      Box, TextOf(Box), Overlay,
      {Position[0], Position[1] + RowHeight * static_cast<float>(Row)},
      {Style.ButtonPaddingX, Style.ButtonPaddingY}, 0.f, Width));
}
}  // namespace

UIDropdown::UIDropdown(std::string DropdownName,
                       std::vector<std::string> Options,
                       std::vector<float> Position, float Width,
                       InputDevice* DeviceToRespondTo,
                       std::function<void(EventQueue&, size_t)> OnChoose,
                       EventQueue* QueueForCallback, int ThreadId)
    : State(std::make_shared<DropdownState>()) {
  const std::string Suffix = "_" + std::to_string(ThreadId);
  State->Options = std::move(Options);
  State->Overlay = "UI_Overlay_" + std::to_string(ThreadId);
  State->Button = DropdownName + Suffix;
  State->Catcher = DropdownName + "_catch" + Suffix;
  State->Position = Position.size() >= 2 ? Position : std::vector<float>{0, 0};
  State->Width = Width;
  if (State->Options.empty()) {
    State->Options.push_back("");
  }

  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(
      CreateOverlayEvent(State->Overlay, DeviceToRespondTo));
  using Press = std::function<void(EventQueue&, float, float)>;
  const auto AddBox = [&](const std::string& Box, const std::string& Caption,
                          int Layer, Press OnPress) {
    RS.RenderQueue->Enqueue(OverlayAddBoxEvent({0.f, 0.f}, {0.f, 0.f}, Box,
                                               UiStyle::Game().ButtonColour,
                                               State->Overlay, true, Layer));
    RS.RenderQueue->Enqueue(OverlayAddTextToPanelEvent{
        Box, TextOf(Box), Caption, "WHITE", {0.f, 0.f}, {1.f, 1.f}});
    RS.RenderQueue->Enqueue(RegisterOnPressCallBackEvent(
        State->Overlay, Box, std::move(OnPress), QueueForCallback));
  };

  std::weak_ptr<DropdownState> Weak = State;
  AddBox(State->Button, "", 0, [Weak](EventQueue&, float, float) {
    if (std::shared_ptr<DropdownState> Shared = Weak.lock()) {
      ShowList(*Shared, true);
    }
  });
  ShowChosen(*State);

  // the whole viewport, under the list: a press outside the list closes it
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent({0.f, 0.f}, {1.f, 1.f},
                                             State->Catcher, kClear,
                                             State->Overlay, false,
                                             kCatchLayer));
  RS.RenderQueue->Enqueue(RegisterOnPressCallBackEvent(
      State->Overlay, State->Catcher,
      [Weak](EventQueue&, float, float) {
        if (std::shared_ptr<DropdownState> Shared = Weak.lock()) {
          ShowList(*Shared, false);
        }
      },
      QueueForCallback, false));

  for (size_t Index = 0; Index < State->Options.size(); ++Index) {
    State->Rows.push_back(DropdownName + "_option" + std::to_string(Index) +
                          Suffix);
    AddBox(State->Rows.back(), State->Options[Index], kListLayer,
           [Weak, Index, OnChoose](EventQueue& Queue, float, float) {
             std::shared_ptr<DropdownState> Shared = Weak.lock();
             if (!Shared) {
               return;
             }
             ShowList(*Shared, false);
             if (Shared->Chosen.exchange(Index) != Index) {
               ShowChosen(*Shared);
               if (OnChoose) OnChoose(Queue, Index);
             }
           });
    Fit(State->Rows.back(), State->Overlay, State->Position, State->Width,
        Index + 1);
  }
  ShowList(*State, false);
}

void UIDropdown::ChangeVisibility(bool Visible) {
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(State->Overlay, State->Button, Visible));
  RenderSystem::GetInstance().RenderQueue->Enqueue(ChangeOverlayVisibilityEvent(
      State->Overlay, TextOf(State->Button), Visible));
  ShowList(*State, false);
}

std::vector<std::string> UIDropdown::BoundedNames() const {
  return {State->Button};
}

size_t UIDropdown::GetChosen() const { return State->Chosen; }

void UIDropdown::SetChosen(size_t Index) {
  if (Index < State->Options.size()) {
    State->Chosen = Index;
    ShowChosen(*State);
  }
}

void UIDropdown::ShowList(const DropdownState& Shared, bool Shown) {
  RenderSystem& RS = RenderSystem::GetInstance();
  for (const std::string& Box : Shared.Rows) {
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(Shared.Overlay, Box, Shown));
    RS.RenderQueue->Enqueue(
        ChangeOverlayVisibilityEvent(Shared.Overlay, TextOf(Box), Shown));
  }
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(Shared.Overlay, Shared.Catcher, Shown));
}

void UIDropdown::ShowChosen(const DropdownState& Shared) {
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditTextEvent(
      TextOf(Shared.Button), Shared.Overlay, {-1.f, -1.f}, {-1.f, -1.f},
      "USE_OLD", Shared.Options[Shared.Chosen] + kOpener));
  Fit(Shared.Button, Shared.Overlay, Shared.Position, Shared.Width, 0);
}
