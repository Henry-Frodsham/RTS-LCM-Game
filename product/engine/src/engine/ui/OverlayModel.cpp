// Copyright (c) 2026 Henry Frodsham
#include "engine/ui/OverlayModel.h"

#include <string>
#include <utility>

bool OverlayModel::AddOverlay(const std::string& Name,
                              ViewPortController* Viewport) {
  if (Overlays.contains(Name)) {
    return false;
  }
  UiOverlay Overlay;
  Overlay.Name = Name;
  Overlay.Viewport = Viewport;
  Overlays.emplace(Name, std::move(Overlay));
  Order.push_back(Name);
  return true;
}

UiOverlay* OverlayModel::FindOverlay(const std::string& Name) {
  auto Found = Overlays.find(Name);
  return Found == Overlays.end() ? nullptr : &Found->second;
}

const UiOverlay* OverlayModel::FindOverlay(const std::string& Name) const {
  auto Found = Overlays.find(Name);
  return Found == Overlays.end() ? nullptr : &Found->second;
}

UiElement* OverlayModel::AddElement(UiElement Element) {
  if (Elements.contains(Element.Name)) {
    return nullptr;
  }
  UiOverlay* Overlay = FindOverlay(Element.Overlay);
  if (Overlay == nullptr) {
    return nullptr;
  }
  if (!Element.Parent.empty()) {
    UiElement* Parent = Find(Element.Parent);
    if (Parent == nullptr || Parent->Kind != UiElementKind::Panel ||
        Parent->Overlay != Element.Overlay) {
      return nullptr;
    }
    Parent->Children.push_back(Element.Name);
  } else {
    Overlay->Elements.push_back(Element.Name);
  }
  const std::string Name = Element.Name;
  return &Elements.emplace(Name, std::move(Element)).first->second;
}

UiElement* OverlayModel::Find(const std::string& Name) {
  auto Found = Elements.find(Name);
  return Found == Elements.end() ? nullptr : &Found->second;
}

const UiElement* OverlayModel::Find(const std::string& Name) const {
  auto Found = Elements.find(Name);
  return Found == Elements.end() ? nullptr : &Found->second;
}

UiBox OverlayModel::DerivedBox(const std::string& Name) const {
  UiBox Box;
  const UiElement* Element = Find(Name);
  if (Element == nullptr) {
    return Box;
  }
  Box.Width = Element->Width;
  Box.Height = Element->Height;
  // up the parents, adding each one's corner. bounded by the element count,
  // in case a parent chain ever loops
  size_t Steps = 0;
  for (const UiElement* Current = Element;
       Current != nullptr && Steps <= Elements.size(); ++Steps) {
    Box.Left += Current->Left;
    Box.Top += Current->Top;
    Current = Current->Parent.empty() ? nullptr : Find(Current->Parent);
  }
  return Box;
}

bool OverlayModel::Contains(const std::string& Name, float X, float Y) const {
  const UiElement* Element = Find(Name);
  if (Element == nullptr || !Element->Visible) {
    return false;
  }
  const UiBox Box = DerivedBox(Name);
  return X >= Box.Left && X <= Box.Left + Box.Width && Y >= Box.Top &&
         Y <= Box.Top + Box.Height;
}
