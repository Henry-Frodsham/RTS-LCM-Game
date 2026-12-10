// Copyright (c) 2026 Henry Frodsham
#include "ui/OverlayMirror.h"

#include <fmt/core.h>

#include <string>

#include "render/RenderColours.h"
#include "render/RmlUiBackend.h"
#include "ui/UiStyle.h"

namespace {
std::string Vw(float Relative) { return fmt::format("{}vw", Relative * 100.f); }
std::string Vh(float Relative) { return fmt::format("{}vh", Relative * 100.f); }

// a UI colour as RCSS has one, or transparent for one that isn't a colour
std::string Css(const std::string& Material) {
  Rgba Colour;
  if (!RenderColours::FlatColour(Material, &Colour)) {
    return "transparent";
  }
  auto Byte = [](float C) { return static_cast<int>(C * 255.f + 0.5f); };
  return fmt::format("rgba({}, {}, {}, {})", Byte(Colour.R), Byte(Colour.G),
                     Byte(Colour.B), Byte(Colour.A));
}

// a panel's colour: its material's, or nothing for a transparent panel and
// for a material that isn't a flat colour, which Ogre's overlays left undrawn
std::string Background(const UiElement& Element) {
  return Element.Transparent ? "transparent" : Css(Element.Material);
}
}  // namespace

Rml::ElementDocument* OverlayMirror::DocumentFor(const UiOverlay& Overlay) {
  auto Found = Documents.find(Overlay.Name);
  if (Found != Documents.end()) {
    return Found->second;
  }
  Rml::Context* Context = FindContext(Overlay.Viewport);
  if (Context == nullptr) {
    return nullptr;
  }
  Rml::ElementDocument* Document = Context->CreateDocument();
  if (Document == nullptr) {
    return nullptr;
  }
  Document->SetProperty("width", "100%");
  Document->SetProperty("height", "100%");
  Document->SetProperty("font-family", kUiFontFamily);
  Document->Show();
  Documents.emplace(Overlay.Name, Document);
  return Document;
}

Rml::Element* OverlayMirror::Find(const OverlayModel& Model,
                                  const std::string& Name) const {
  const UiElement* Element = Model.Find(Name);
  if (Element == nullptr) {
    return nullptr;
  }
  auto Found = Documents.find(Element->Overlay);
  return Found == Documents.end() ? nullptr
                                  : Found->second->GetElementById(Name);
}

void OverlayMirror::Sync(const OverlayModel& Model, const std::string& Name) {
  const UiElement* Element = Model.Find(Name);
  const UiOverlay* Overlay =
      Element != nullptr ? Model.FindOverlay(Element->Overlay) : nullptr;
  if (Overlay == nullptr) {
    return;
  }
  Rml::Element* Mirrored = Find(Model, Name);
  if (Mirrored == nullptr) {
    Rml::ElementDocument* Document = DocumentFor(*Overlay);
    if (Document == nullptr) return;
    Rml::Element* Parent = Element->Parent.empty()
                               ? Document
                               : Document->GetElementById(Element->Parent);
    if (Parent == nullptr) return;
    Mirrored = Parent->AppendChild(Document->CreateElement("div"));
    Mirrored->SetId(Name);
    Mirrored->SetProperty("position", "absolute");
  }

  // centred text grows either side of Left: it is given its own width and
  // centred in it
  const float Left =
      Element->Centred ? Element->Left - Element->Width * 0.5f : Element->Left;
  Mirrored->SetProperty("left", Vw(Left));
  Mirrored->SetProperty("top", Vh(Element->Top));
  Mirrored->SetProperty("width", Vw(Element->Width));
  Mirrored->SetProperty("height", Vh(Element->Height));
  Mirrored->SetProperty("display", Element->Visible ? "block" : "none");
  if (Element->Layer != 0) {
    Mirrored->SetProperty("z-index", std::to_string(Element->Layer));
  }

  const UiStyle& Style = UiStyle::Game();
  // a child is placed from inside its parent's border, so text is pulled back
  // over the border to sit where the model has it. a box (a progress bar's
  // fill) is kept inside the border instead, at most the space within it, so
  // it never hides the edge
  const UiElement* Parent = Model.Find(Element->Parent);
  const bool InBorder = Parent != nullptr && Parent->Bordered;
  const bool KeptInside = InBorder && Element->Kind == UiElementKind::Panel;
  const std::string Inset =
      InBorder && !KeptInside ? Vh(-Style.BorderWidth) : "0px";
  Mirrored->SetProperty("margin-left", Inset);
  Mirrored->SetProperty("margin-top", Inset);
  if (KeptInside) {
    Mirrored->SetProperty("max-width", "100%");
    Mirrored->SetProperty("max-height", "100%");
  }

  if (Element->Kind == UiElementKind::Panel) {
    Mirrored->SetProperty("background-color", Background(*Element));
    if (Element->Bordered) {
      // inside the box, so it stays the size the model gives it
      Mirrored->SetProperty("box-sizing", "border-box");
      Mirrored->SetProperty("border-width", Vh(Style.BorderWidth));
      Mirrored->SetProperty("border-color", Css(Style.BorderColour));
    }
    return;
  }
  // text is drawn in the style's colour whatever its material
  Mirrored->SetProperty("color", Css(Style.TextColour));
  Mirrored->SetProperty("font-size", Vh(Element->CharHeight));
  Mirrored->SetProperty("line-height", "1.0");
  Mirrored->SetProperty("white-space", "nowrap");
  Mirrored->SetProperty("text-align", Element->Centred ? "center" : "left");
  Mirrored->SetProperty("overflow", Element->Clipped ? "hidden" : "visible");
  Mirrored->SetInnerRML(Rml::StringUtilities::EncodeRml(Element->Caption));
}

void OverlayMirror::Rehome(const OverlayModel& Model,
                           const std::string& OverlayName) {
  const UiOverlay* Overlay = Model.FindOverlay(OverlayName);
  auto Found = Documents.find(OverlayName);
  if (Overlay == nullptr || Found == Documents.end() ||
      Found->second->GetContext() == FindContext(Overlay->Viewport)) {
    return;
  }
  Found->second->Close();
  Documents.erase(Found);
  for (const std::string& Name : Overlay->Elements) {
    SyncTree(Model, Name);
  }
}

void OverlayMirror::SyncTree(const OverlayModel& Model,
                             const std::string& Name) {
  Sync(Model, Name);
  if (const UiElement* Element = Model.Find(Name)) {
    for (const std::string& Child : Element->Children) {
      SyncTree(Model, Child);
    }
  }
}

float OverlayMirror::MeasureCaption(const OverlayModel& Model,
                                    const std::string& Name,
                                    bool UpdateFirst) {
  const UiElement* Element = Model.Find(Name);
  Rml::Element* Mirrored = Find(Model, Name);
  if (Element == nullptr || Mirrored == nullptr) {
    return 0.f;
  }
  Rml::Context* Context = Mirrored->GetContext();
  // the font size is a computed value, so the styles have to be current
  if (UpdateFirst) Context->Update();
  const int Width = Context->GetDimensions().x;
  if (Width <= 0) {
    return 0.f;
  }
  const int Caption =
      Rml::ElementUtilities::GetStringWidth(Mirrored, Element->Caption);
  return static_cast<float>(Caption) / static_cast<float>(Width);
}

float OverlayMirror::HeightToWidth(const OverlayModel& Model,
                                   const std::string& Name) const {
  Rml::Element* Mirrored = Find(Model, Name);
  if (Mirrored == nullptr) {
    return 1.f;
  }
  const Rml::Vector2i Size = Mirrored->GetContext()->GetDimensions();
  return Size.x > 0 ? static_cast<float>(Size.y) / static_cast<float>(Size.x)
                    : 1.f;
}
