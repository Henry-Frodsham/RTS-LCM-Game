// Copyright (c) 2026 Henry Frodsham
#include "engine/ui/UiDump.h"

#include <RmlUi/Core.h>

#include <string>
#include <utility>

namespace {
using nlohmann::json;

// what RmlUi drew Name as: whether it shows, and the box it was laid out in,
// as the model has its own. null for an element never drawn
json Drawn(const OverlayController& Overlays, const std::string& Name,
           bool* Shows) {
  Rml::Element* Element = Overlays.FindDrawn(Name);
  *Shows = false;
  if (Element == nullptr) return nullptr;
  *Shows = Element->GetComputedValues().display() != Rml::Style::Display::None;
  const Rml::Vector2i Size = Element->GetContext() != nullptr
                                 ? Element->GetContext()->GetDimensions()
                                 : Rml::Vector2i(1, 1);
  const float W = static_cast<float>(Size.x > 0 ? Size.x : 1);
  const float H = static_cast<float>(Size.y > 0 ? Size.y : 1);
  return {{"shows", *Shows},
          {"left", Element->GetAbsoluteLeft() / W},
          {"top", Element->GetAbsoluteTop() / H},
          {"width", Element->GetOffsetWidth() / W},
          {"height", Element->GetOffsetHeight() / H}};
}

// Name, then what is inside it, into List: those that show either way
void ListElement(const OverlayController& Overlays, const std::string& Name,
                 json* List) {
  const OverlayModel& Model = Overlays.GetModel();
  const UiElement* Element = Model.Find(Name);
  if (Element == nullptr) return;
  bool Shows = false;
  json Seen = Drawn(Overlays, Name, &Shows);
  if (Element->Visible || Shows) {
    const UiBox Box = Model.DerivedBox(Name);
    json Each = {{"name", Name},
                 {"model", {{"shows", Element->Visible},
                            {"left", Box.Left},
                            {"top", Box.Top},
                            {"width", Box.Width},
                            {"height", Box.Height}}},
                 {"drawn", std::move(Seen)},
                 {"diverged", Element->Visible != Shows}};
    if (Element->Kind == UiElementKind::Text) {
      Each["caption"] = Element->Caption;
    }
    List->push_back(std::move(Each));
  }
  for (const std::string& Child : Element->Children) {
    ListElement(Overlays, Child, List);
  }
}
}  // namespace

nlohmann::json DumpUi(const OverlayController& Overlays) {
  const OverlayModel& Model = Overlays.GetModel();
  json Out = {{"frame", Overlays.Frames()}};
  json List = json::array();
  for (const std::string& Name : Model.OverlayOrder()) {
    const UiOverlay* Overlay = Model.FindOverlay(Name);
    if (Overlay == nullptr) continue;
    json Each = {{"name", Name},
                 {"visible", Overlay->Visible},
                 {"layer", Overlay->Layer}};
    if (Overlay->Layer == UiOverlay::kWorldLayer) {
      Each["pinned"] = Overlay->Elements.size();
    } else {
      json Elements = json::array();
      for (const std::string& Element : Overlay->Elements) {
        ListElement(Overlays, Element, &Elements);
      }
      Each["elements"] = std::move(Elements);
    }
    List.push_back(std::move(Each));
  }
  Out["overlays"] = std::move(List);
  json Trail = json::array();
  for (const UiNote& Note : Overlays.Trail()) {
    Trail.push_back({{"frame", Note.Frame}, {"what", Note.What}});
  }
  Out["trail"] = std::move(Trail);
  return Out;
}
