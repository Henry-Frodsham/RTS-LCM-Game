// Copyright (c) 2026 Henry Frodsham
#include "engine/ui/OverlayMirror.h"

#include <fmt/core.h>

#include <iterator>
#include <string>

#include "engine/core/PerfZones.h"
#include "engine/core/Utf8Text.h"

#include "engine/render/RenderColours.h"
#include "engine/render/RmlUiBackend.h"
#include "engine/ui/UiStyle.h"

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

// the font size text is measured at for Fitted. a string's width scales with
// its font size, so one measure does for every size
constexpr int kMeasureSize = 64;

// the width of Text's box in its font sizes, in Context: what decides how
// much of its caption fits. 0 if Context has no size yet
float RoomFor(const UiElement& Text, Rml::Context* Context) {
  const Rml::Vector2i Size = Context->GetDimensions();
  const float FontPx = Text.CharHeight * static_cast<float>(Size.y);
  return FontPx > 0.f ? Text.Width * static_cast<float>(Size.x) / FontPx
                      : 0.f;
}

// Caption as it fits a box Room font sizes wide: whole if it fits, else cut
// short and ending in "..."
std::string Fitted(const std::string& Caption, float Room) {
  Rml::FontEngineInterface* Fonts = Rml::GetFontEngineInterface();
  const Rml::FontFaceHandle Face =
      Fonts == nullptr ? 0
                       : Fonts->GetFontFaceHandle(
                             // RmlUi keeps family names in lower case
                             Rml::StringUtilities::ToLower(kUiFontFamily),
                             Rml::Style::FontStyle::Normal,
                             Rml::Style::FontWeight::Normal, kMeasureSize);
  if (Face == 0 || Room <= 0.f) {
    return Caption;
  }
  const Rml::String Language;
  const auto Fits = [&](const std::string& Line) {
    return static_cast<float>(Fonts->GetStringWidth(
               Face, Line, Rml::TextShapingContext{Language})) <=
           Room * kMeasureSize;
  };
  if (Fits(Caption)) {
    return Caption;
  }
  std::string Cut = Caption;
  while (!Cut.empty()) {
    Utf8EraseLast(&Cut);
    while (!Cut.empty() && Cut.back() == ' ') Cut.pop_back();
    if (Fits(Cut + "...")) break;
  }
  return Cut + "...";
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
  // documents stack by z-index before the order they were made or focused in
  Document->SetProperty("z-index", std::to_string(Overlay.Layer));
  Document->Show();
  Documents.emplace(Overlay.Name, Document);
  return Document;
}

Rml::Element* OverlayMirror::Find(const OverlayModel& Model,
                                  const std::string& Name) const {
  // every element drawn was made by Sync, which keeps it
  const auto Found = Mirrors.find(Name);
  return Model.Find(Name) != nullptr && Found != Mirrors.end()
             ? Found->second.Element
             : nullptr;
}

void OverlayMirror::Sync(const OverlayModel& Model, const std::string& Name) {
  PERF_ZONE("uimirror/Sync");
  const UiElement* Element = Model.Find(Name);
  const UiOverlay* Overlay =
      Element != nullptr ? Model.FindOverlay(Element->Overlay) : nullptr;
  if (Overlay == nullptr) {
    return;
  }
  Mirrored* Entry = nullptr;
  if (auto Found = Mirrors.find(Name); Found != Mirrors.end()) {
    Entry = &Found->second;
  } else {
    Rml::ElementDocument* Document = DocumentFor(*Overlay);
    if (Document == nullptr) return;
    Rml::Element* Parent = Document;
    if (!Element->Parent.empty()) {
      auto ParentFound = Mirrors.find(Element->Parent);
      if (ParentFound == Mirrors.end()) return;
      Parent = ParentFound->second.Element;
    }
    Entry = &Mirrors[Name];
    Entry->Element = Parent->AppendChild(Document->CreateElement("div"));
    Entry->Element->SetId(Name);
    Entry->Element->SetProperty("position", "absolute");
  }
  const auto Prop = [Entry](const std::string& Property,
                            const std::string& Value) {
    Set(Entry, Property, Value);
  };

  SetBox(Entry, *Element);
  Prop("display", Element->Visible ? "block" : "none");
  Prop("opacity", fmt::format("{}", Element->Opacity));
  if (Element->Layer != 0) {
    Prop("z-index", std::to_string(Element->Layer));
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
  Prop("margin-left", Inset);
  Prop("margin-top", Inset);
  if (KeptInside) {
    Prop("max-width", "100%");
    Prop("max-height", "100%");
  }

  if (Element->Kind == UiElementKind::Panel) {
    Prop("background-color", Background(*Element));
    if (Element->Bordered) {
      // inside the box, so it stays the size the model gives it
      Prop("box-sizing", "border-box");
      Prop("border-width", Vh(Style.BorderWidth));
      Prop("border-color", Css(Style.BorderColour));
    }
    return;
  }
  // text is drawn in its own colour if it has one, else the style's,
  // whatever its material
  Prop("color", Css(Element->TextColour.empty() ? Style.TextColour
                                                : Element->TextColour));
  Prop("font-size", Vh(Element->CharHeight));
  Prop("line-height", "1.0");
  Prop("white-space", "nowrap");
  Prop("text-align", Element->Centred ? "center" : "left");
  Prop("overflow", Element->Clipped ? "hidden" : "visible");
  SetCaption(Entry, *Element);
}

void OverlayMirror::SetCaption(Mirrored* Entry, const UiElement& Element) {
  PERF_ZONE("uimirror/SetCaption");
  std::string Shown = Element.Caption;
  if (Element.Ellipsis) {
    const float Room = RoomFor(Element, Entry->Element->GetContext());
    // banners are placed every frame, and almost always fit as they did
    if (Element.Caption == Entry->FittedCaption && Room == Entry->FittedRoom) {
      return;
    }
    Entry->FittedCaption = Element.Caption;
    Entry->FittedRoom = Room;
    Entry->FittedShown = Fitted(Element.Caption, Room);
    Shown = Entry->FittedShown;
  }
  // setting the inner RML throws the text away and builds it again
  std::string& Caption = Entry->Applied["#caption"];
  const std::string Rml = Rml::StringUtilities::EncodeRml(Shown);
  if (Caption != Rml || Entry->Element->GetNumChildren() == 0) {
    Entry->Element->SetInnerRML(Rml);
    Caption = Rml;
  }
}

void OverlayMirror::Place(const OverlayModel& Model, const std::string& Name) {
  const UiElement* Element = Model.Find(Name);
  auto Found = Mirrors.find(Name);
  if (Element == nullptr || Found == Mirrors.end()) {
    Sync(Model, Name);  // not drawn yet, so drawn whole
    return;
  }
  SetBox(&Found->second, *Element);
  // a new width can fit more or less of the caption
  if (Element->Kind == UiElementKind::Text && Element->Ellipsis) {
    SetCaption(&Found->second, *Element);
  }
}

void OverlayMirror::RefitCaptions(const OverlayModel& Model,
                                  Rml::Context* Context) {
  PERF_ZONE("uimirror/RefitCaptions");
  for (auto& [Name, Entry] : Mirrors) {
    const UiElement* Element = Model.Find(Name);
    if (Element != nullptr && Element->Ellipsis &&
        Entry.Element->GetContext() == Context) {
      SetCaption(&Entry, *Element);
    }
  }
}

void OverlayMirror::Set(Mirrored* Entry, const std::string& Property,
                        const std::string& Value) {
  std::string& Last = Entry->Applied[Property];
  if (Last == Value) {
    return;
  }
  Entry->Element->SetProperty(Property, Value);
  Last = Value;
}

void OverlayMirror::SetBox(Mirrored* Entry, const UiElement& Element) {
  // centred text grows either side of Left: it is given its own width and
  // centred in it
  const float Left =
      Element.Centred ? Element.Left - Element.Width * 0.5f : Element.Left;
  // as numbers rather than text, which RmlUi would only parse back
  const struct {
    Rml::PropertyId Id;
    float Value;
    Rml::Unit Unit;
  } Box[4] = {{Rml::PropertyId::Left, Left * 100.f, Rml::Unit::VW},
              {Rml::PropertyId::Top, Element.Top * 100.f, Rml::Unit::VH},
              {Rml::PropertyId::Width, Element.Width * 100.f, Rml::Unit::VW},
              {Rml::PropertyId::Height, Element.Height * 100.f,
               Rml::Unit::VH}};
  for (int Index = 0; Index < 4; ++Index) {
    if (Entry->Box[Index] != Box[Index].Value) {
      Entry->Element->SetProperty(
          Box[Index].Id, Rml::Property(Box[Index].Value, Box[Index].Unit));
      Entry->Box[Index] = Box[Index].Value;
    }
  }
}

void OverlayMirror::Rehome(const OverlayModel& Model,
                           const std::string& OverlayName) {
  PERF_ZONE("uimirror/Rehome");
  const UiOverlay* Overlay = Model.FindOverlay(OverlayName);
  auto Found = Documents.find(OverlayName);
  if (Overlay == nullptr || Found == Documents.end() ||
      Found->second->GetContext() == FindContext(Overlay->Viewport)) {
    return;
  }
  // its elements go with it, and are made again in the new one
  for (auto It = Mirrors.begin(); It != Mirrors.end();) {
    It = It->second.Element->GetOwnerDocument() == Found->second
             ? Mirrors.erase(It)
             : std::next(It);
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
  PERF_ZONE("uimirror/MeasureCaption");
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

std::string OverlayMirror::Mismatch(const OverlayModel& Model,
                                    const std::string& Name) const {
  const UiElement* Element = Model.Find(Name);
  const auto Found = Mirrors.find(Name);
  if (Element == nullptr) return "";
  if (Found == Mirrors.end()) return "not drawn";
  const Mirrored& Entry = Found->second;
  const float Left =
      Element->Centred ? Element->Left - Element->Width * 0.5f : Element->Left;
  const struct {
    const char* Label;
    Rml::PropertyId Id;
    float Value;
    Rml::Unit Unit;
  } Box[4] = {{"left", Rml::PropertyId::Left, Left * 100.f, Rml::Unit::VW},
              {"top", Rml::PropertyId::Top, Element->Top * 100.f,
               Rml::Unit::VH},
              {"width", Rml::PropertyId::Width, Element->Width * 100.f,
               Rml::Unit::VW},
              {"height", Rml::PropertyId::Height, Element->Height * 100.f,
               Rml::Unit::VH}};
  for (const auto& Side : Box) {
    const Rml::Property* Drawn = Entry.Element->GetLocalProperty(Side.Id);
    if (Drawn == nullptr || Drawn->unit != Side.Unit ||
        Drawn->Get<float>() != Side.Value) {
      return std::string(Side.Label) + " is not as the model has it";
    }
  }
  const Rml::Property* Display = Entry.Element->GetLocalProperty("display");
  const std::string Shown = Display == nullptr ? "" : Display->ToString();
  if ((Shown == "none") == Element->Visible) {
    return Element->Visible ? "hidden but visible in the model"
                            : "shown but hidden in the model";
  }
  return "";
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
