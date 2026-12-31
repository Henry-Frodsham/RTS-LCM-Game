// Copyright (c) 2026 Henry Frodsham
#include "engine/ui/UIGroupedBoundBox.h"

#include <string>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayName.h"

UIGroupedBoundBox::UIGroupedBoundBox(
    std::string GroupName, const std::vector<const UIElement*>& Members,
    int ThreadId, int Raise)
    : BoxName(GroupName + "_" + std::to_string(ThreadId)),
      OverlayName(PlayerOverlayName(ThreadId)) {
  std::vector<std::string> Names;
  for (const UIElement* Member : Members) {
    if (Member == nullptr) continue;
    for (const std::string& Name : Member->BoundedNames()) {
      Names.push_back(Name);
    }
  }
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      OverlayGroupEvent(BoxName, OverlayName, Names, Raise));
}

void UIGroupedBoundBox::ChangeVisibility(bool Visible) {
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(OverlayName, BoxName, Visible));
}
