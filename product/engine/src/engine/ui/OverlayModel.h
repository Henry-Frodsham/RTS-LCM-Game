// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

class ViewPortController;

// the screen space UI as plain data: every overlay, and every panel and
// piece of text in it, where it is, what colour, what it says and whether it
// shows. OverlayController keeps it and does its layout and hit tests on it,
// and RmlUi draws it (OverlayMirror.h)
//
// positions and sizes are in the overlay's viewport's relative space, 0 to 1
// across and down, origin top left. a child's position is from its parent's
// top left corner (its size is not scaled by the parent's)

enum class UiElementKind { Panel, Text };

struct UiElement {
  std::string Name;
  UiElementKind Kind = UiElementKind::Panel;
  std::string Overlay;
  // the panel it sits in, or empty for one of the overlay's own elements
  std::string Parent;
  std::vector<std::string> Children;

  float Left = 0.f;
  float Top = 0.f;
  float Width = 0.f;
  float Height = 0.f;

  // a material name ("RED", "BLUE" ...) for its colour. a transparent panel
  // has none drawn
  std::string Material;
  bool Transparent = false;
  bool Visible = true;
  // 0 clear to 1 solid, over the element and what it holds
  float Opacity = 1.f;
  // panels only: drawn with the UiStyle's border, inside its box
  bool Bordered = false;
  // drawn behind everything in its overlay on a higher layer: a grouped
  // bound box sits below 0, so it never covers what it encloses
  int Layer = 0;

  // text only
  std::string Caption;
  // a material name or #RRGGBB, empty for the style's text colour
  std::string TextColour;
  float CharHeight = 0.025f;
  // centred text grows either side of Left, otherwise to its right
  bool Centred = false;
  // cut off at its box rather than running past it
  bool Clipped = false;
  // a caption too wide for its box is drawn cut short, ending in "...".
  // Caption stays whole
  bool Ellipsis = false;

  bool operator==(const UiElement&) const = default;
};

struct UiOverlay {
  std::string Name;
  // whether an overlay drawn over every viewport shows. one that belongs to
  // a viewport always shows over it (see IsOverlayDrawnOver)
  bool Visible = false;
  // the viewport it is drawn over, or null for one drawn over every viewport
  ViewPortController* Viewport = nullptr;
  // its own elements, in the order they were added (drawn in that order)
  std::vector<std::string> Elements;
  // where it is drawn among its viewport's overlays: a higher layer draws
  // over a lower one, whichever was made first
  int Layer = 0;

  // what is pinned to the globe (unit banners, health bars), drawn under
  // every overlay of the UI
  static constexpr int kWorldLayer = -1;
};

// one thing the UI was told to do, and the frame it came in
struct UiNote {
  uint64_t Frame = 0;
  std::string What;
};

// a box in the viewport's relative space
struct UiBox {
  float Left = 0.f;
  float Top = 0.f;
  float Width = 0.f;
  float Height = 0.f;
};

class OverlayModel {
 public:
  // false if one of that name exists already
  bool AddOverlay(const std::string& Name, ViewPortController* Viewport);
  UiOverlay* FindOverlay(const std::string& Name);
  const UiOverlay* FindOverlay(const std::string& Name) const;

  // adds Element to its overlay, or to its parent panel if it names one.
  // null, with nothing added, when the name is taken, the overlay doesn't
  // exist, or the parent isn't a panel in it
  UiElement* AddElement(UiElement Element);
  UiElement* Find(const std::string& Name);
  const UiElement* Find(const std::string& Name) const;

  // where an element is in its viewport: its own position added to its
  // parents'
  UiBox DerivedBox(const std::string& Name) const;

  // whether a point lands on the element: it shows, and the point is inside
  // its derived box, edges included (as Ogre's findElementAt has it). an
  // overlay being hidden doesn't stop it, which is also how Ogre had it
  bool Contains(const std::string& Name, float X, float Y) const;

  // overlays in the order they were made
  const std::vector<std::string>& OverlayOrder() const { return Order; }

 private:
  std::unordered_map<std::string, UiOverlay> Overlays;
  std::unordered_map<std::string, UiElement> Elements;
  std::vector<std::string> Order;
};
