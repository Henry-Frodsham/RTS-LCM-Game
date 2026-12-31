// Copyright (c) 2026 Henry Frodsham
#include "engine/ui/UINumberEntry.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "engine/render/RenderSystem.h"

namespace {
// as far above the box as a slider's label is above its track
constexpr float kLabelOffset = 0.033f;
}  // namespace

UINumberEntry::UINumberEntry(std::string EntryName, std::string LabelText,
                             std::vector<float> Position, float Width,
                             InputDevice* DeviceToRespondTo,
                             EventQueue* QueueForCallback, int ThreadId,
                             uint32_t Initial)
    : UITextEntry(EntryName, std::move(Position), Width, DeviceToRespondTo,
                  nullptr, QueueForCallback, ThreadId,
                  std::to_string(std::min(Initial, kLargest)), kDigits,
                  true) {
  // inside the box, so it shows and hides with it
  const std::string Suffix = "_" + std::to_string(ThreadId);
  RenderSystem::GetInstance().RenderQueue->Enqueue(OverlayAddTextToPanelEvent{
      EntryName + Suffix, EntryName + "_label" + Suffix, std::move(LabelText),
      "WHITE", {0.f, -kLabelOffset}, {Width, kLabelOffset}});
}

// only digits are ever typed, and never more than fit
uint32_t UINumberEntry::GetNumber() const {
  const std::string Text = GetText();
  return Text.empty() ? 0u : static_cast<uint32_t>(std::stoul(Text));
}

void UINumberEntry::SetNumber(uint32_t Number) {
  SetText(std::to_string(std::min(Number, kLargest)));
}
