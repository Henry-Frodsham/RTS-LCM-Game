// Copyright (c) 2026 Henry Frodsham
#include "UiDrawList.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "RenderColours.h"

namespace {
// an element waiting to be drawn, with the number Ogre would have drawn it by
struct Queued {
  uint16_t Order;
  const std::string* Overlay;
  const UiElement* Element;
};

// Ogre's OverlayContainer::_notifyZOrder: a panel takes Order and its children
// follow it, in name order, each one higher. returns the next free number
uint16_t Number(const OverlayModel& Model, const std::string& Name,
                const std::string& Overlay, uint16_t Order, bool ParentShows,
                std::vector<Queued>* Out) {
  const UiElement* Element = Model.Find(Name);
  if (Element == nullptr) {
    return Order;
  }
  const bool Shows = ParentShows && Element->Visible;
  if (Shows) {
    Out->push_back({Order, &Overlay, Element});
  }
  if (Element->Kind != UiElementKind::Panel) {
    return static_cast<uint16_t>(Order + 1);
  }
  std::vector<std::string> Children = Element->Children;
  std::sort(Children.begin(), Children.end());
  uint16_t Next = static_cast<uint16_t>(Order + 1);
  for (const std::string& Child : Children) {
    Next = Number(Model, Child, Overlay, Next, Shows, Out);
  }
  return Next;
}

void AddColourQuad(UiDrawList* List, const UiBox& Box, uint32_t Abgr) {
  const float L = Box.Left, T = Box.Top;
  const float R = Box.Left + Box.Width, B = Box.Top + Box.Height;
  const UiColourVertex Corners[6] = {{L, T, 0.f, Abgr}, {R, T, 0.f, Abgr},
                                     {R, B, 0.f, Abgr}, {L, T, 0.f, Abgr},
                                     {R, B, 0.f, Abgr}, {L, B, 0.f, Abgr}};
  List->Colour.insert(List->Colour.end(), std::begin(Corners),
                      std::end(Corners));
}

// the glyphs of Text's caption, from Left (or either side of it, centred)
// along its top. returns whether any glyph was drawn
bool AddCaption(UiDrawList* List, const UiElement& Text, const UiBox& Box,
                const UiFont& Font, float Aspect) {
  if (!Font.IsLoaded() || Aspect <= 0.f) {
    return false;
  }
  const uint32_t White = PackAbgr(1.f, 1.f, 1.f, 1.f);
  const float Height = Text.CharHeight;
  float X = Box.Left;
  if (Text.Centred) {
    X -= Font.MeasureWidth(Text.Caption, Height, Aspect) * 0.5f;
  }
  const float T = Box.Top, B = Box.Top + Height;
  bool Any = false;
  for (char Character : Text.Caption) {
    const unsigned char Code = static_cast<unsigned char>(Character);
    const float Width = Font.Advance(Code) * Height / Aspect;
    UiGlyph G;
    if (Font.Glyph(Code, &G)) {
      const float L = X, R = X + Width;
      const UiTextVertex Corners[6] = {
          {L, T, 0.f, White, G.U0, G.V0}, {R, T, 0.f, White, G.U1, G.V0},
          {R, B, 0.f, White, G.U1, G.V1}, {L, T, 0.f, White, G.U0, G.V0},
          {R, B, 0.f, White, G.U1, G.V1}, {L, B, 0.f, White, G.U0, G.V1}};
      List->Text.insert(List->Text.end(), std::begin(Corners),
                        std::end(Corners));
      Any = true;
    }
    X += Width;
  }
  return Any;
}

// starts a new batch unless the last one is the same kind and carries on
void Extend(UiDrawList* List, UiBatchKind Kind, uint32_t First,
            uint32_t Count) {
  if (Count == 0) {
    return;
  }
  if (!List->Batches.empty() && List->Batches.back().Kind == Kind &&
      List->Batches.back().First + List->Batches.back().Count == First) {
    List->Batches.back().Count += Count;
    return;
  }
  List->Batches.push_back({Kind, First, Count});
}
}  // namespace

uint32_t PackAbgr(float R, float G, float B, float A) {
  auto Byte = [](float V) {
    return static_cast<uint32_t>(std::lround(std::clamp(V, 0.f, 1.f) * 255.f));
  };
  return (Byte(A) << 24) | (Byte(B) << 16) | (Byte(G) << 8) | Byte(R);
}

bool IsOverlayDrawnOver(const UiOverlay& Overlay,
                        const ViewPortController* Viewport) {
  if (Overlay.Viewport != nullptr) {
    return Overlay.Viewport == Viewport;
  }
  return Overlay.Visible;
}

UiDrawList BuildUiDrawList(const OverlayModel& Model,
                           const ViewPortController* Viewport,
                           const UiFont& Font, float Aspect) {
  // Ogre's Overlay::assignZOrders, with every overlay at its default z order
  // of 100
  constexpr uint16_t kFirstOrder = 100 * 100;

  std::vector<std::string> Names = Model.OverlayOrder();
  std::sort(Names.begin(), Names.end());

  std::vector<Queued> Queue;
  for (const std::string& Name : Names) {
    const UiOverlay* Overlay = Model.FindOverlay(Name);
    if (Overlay == nullptr || !IsOverlayDrawnOver(*Overlay, Viewport)) {
      continue;
    }
    uint16_t Order = kFirstOrder;
    for (const std::string& Root : Overlay->Elements) {
      Order = Number(Model, Root, Overlay->Name, Order, true, &Queue);
    }
  }
  // the overlays were visited in name order, so a stable sort by number
  // leaves ties in that order
  std::stable_sort(Queue.begin(), Queue.end(),
                   [](const Queued& A, const Queued& B) {
                     return A.Order < B.Order;
                   });

  UiDrawList List;
  for (const Queued& Item : Queue) {
    const UiElement& Element = *Item.Element;
    const UiBox Box = Model.DerivedBox(Element.Name);
    if (Element.Kind == UiElementKind::Panel) {
      Rgba Colour;
      if (Element.Transparent ||
          !RenderColours::FlatColour(Element.Material, &Colour)) {
        continue;
      }
      const uint32_t First = static_cast<uint32_t>(List.Colour.size());
      AddColourQuad(&List, Box, PackAbgr(Colour.R, Colour.G, Colour.B,
                                         Colour.A));
      Extend(&List, UiBatchKind::Colour, First,
             static_cast<uint32_t>(List.Colour.size()) - First);
      List.Drawn.push_back(Element.Name);
    } else {
      const uint32_t First = static_cast<uint32_t>(List.Text.size());
      if (AddCaption(&List, Element, Box, Font, Aspect)) {
        Extend(&List, UiBatchKind::Text, First,
               static_cast<uint32_t>(List.Text.size()) - First);
        List.Drawn.push_back(Element.Name);
      }
    }
  }
  return List;
}
