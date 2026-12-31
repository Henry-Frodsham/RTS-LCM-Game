// Copyright (c) 2026 Henry Frodsham
#include "engine/ui/UITextEntry.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/core/Utf8Text.h"
#include "engine/ui/OverlayName.h"

UITextEntry::UITextEntry(
    std::string EntryName, std::vector<float> Position, float Width,
    InputDevice* DeviceToRespondTo,
    std::function<void(EventQueue&, const std::string&)> ChangeCallback,
    EventQueue* QueueForCallback, int ThreadId, std::string InitialText,
    size_t MaxLength, bool DigitsOnly,
    std::function<void(EventQueue&, const std::string&)> SubmitCallback)
    : State(std::make_shared<EntryState>()), Longest(MaxLength) {
  const std::string Suffix = "_" + std::to_string(ThreadId);
  BoxName = EntryName + Suffix;
  TextName = EntryName + "_text" + Suffix;
  OverlayName = PlayerOverlayName(ThreadId);
  if (Position.size() < 2) {
    Position = {0.f, 0.f};
  }

  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(CreateOverlayEvent(OverlayName, DeviceToRespondTo));

  State->Text = Utf8AppendWithin("", InitialText, MaxLength);
  std::shared_ptr<EntryState> Shared = State;
  OverlayAddTextEntryEvent Add(
      BoxName, TextName, EntryName + "_caret" + Suffix, OverlayName, Position,
      Width, std::move(InitialText), MaxLength,
      [Shared, Callback = std::move(ChangeCallback)](EventQueue& Queue,
                                                    const std::string& Text) {
        {
          std::lock_guard<std::mutex> Lock(Shared->Guard);
          Shared->Text = Text;
        }
        if (Callback) Callback(Queue, Text);
      },
      QueueForCallback, DigitsOnly);
  Add.OnSubmit = std::move(SubmitCallback);
  RS.RenderQueue->Enqueue(std::move(Add));
}

void UITextEntry::Focus() const {
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      FocusTextEntryEvent(BoxName));
}

void UITextEntry::ChangeVisibility(bool Visible) {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, BoxName, Visible));
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, TextName, Visible));
}

std::string UITextEntry::GetText() const {
  std::lock_guard<std::mutex> Lock(State->Guard);
  return State->Text;
}

void UITextEntry::SetText(std::string NewText) {
  NewText = Utf8AppendWithin("", NewText, Longest);
  {
    std::lock_guard<std::mutex> Lock(State->Guard);
    State->Text = NewText;
  }
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayEditTextEvent(
      TextName, OverlayName, {-1.f, -1.f}, {-1.f, -1.f}, "USE_OLD",
      std::move(NewText)));
}
