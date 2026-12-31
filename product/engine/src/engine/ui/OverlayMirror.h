// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <RmlUi/Core.h>

#include <functional>
#include <string>
#include <unordered_map>

#include "engine/ui/OverlayModel.h"

// draws an OverlayModel with RmlUi. each overlay is a document in the RmlUi
// context of the viewport it belongs to (or the shared one, for an overlay
// drawn over every viewport), and each of its panels and pieces of text an
// element in that document, placed in viewport units (vw, vh), so the model's
// 0 to 1 space is the viewport's whatever its size.
//
// the model stays what the UI is: hit tests and layout numbers are its own,
// and nothing here is read back but the width of a caption, which only the
// font can say. main thread only, as RmlUi is
class OverlayMirror {
 public:
  // the context an overlay drawn over Viewport goes in; Viewport is null for
  // one drawn over every viewport. may give null, and then nothing is drawn
  using ContextFinder = std::function<Rml::Context*(ViewPortController*)>;

  explicit OverlayMirror(ContextFinder Finder) : FindContext(Finder) {}

  // writes the element as the model has it, making it (and its overlay's
  // document) the first time. an element whose parent isn't mirrored, or
  // whose overlay has no context, is left out
  void Sync(const OverlayModel& Model, const std::string& Name);
  // writes only the element's place and size, as the model has them: what
  // moving it changes. the health bars and banners move every frame, so
  // this is the path they take (OverlayController::PlaceElement)
  void Place(const OverlayModel& Model, const std::string& Name);

  // how wide the text element's caption is laid out, in its viewport's
  // relative space. 0 for an element that isn't mirrored. its context is
  // updated first, a whole layout, unless the caller has just done so
  float MeasureCaption(const OverlayModel& Model, const std::string& Name,
                       bool UpdateFirst = true);

  // the height of the element's viewport over its width, as its context is
  // laid out: what turns a length in viewport heights into one in widths.
  // 1 for an element that isn't mirrored
  float HeightToWidth(const OverlayModel& Model,
                      const std::string& Name) const;

  // fits every Ellipsis caption drawn in Context to its box again, once the
  // context is a new size
  void RefitCaptions(const OverlayModel& Model, Rml::Context* Context);

  // the element mirroring Name, or null
  Rml::Element* Find(const OverlayModel& Model, const std::string& Name) const;

  // how the drawn element differs from the model's, or empty if it is as the
  // model has it: not drawn, or its place, size or visibility not as written.
  // for catching a mirror that has drifted
  std::string Mismatch(const OverlayModel& Model,
                       const std::string& Name) const;

  // draws the overlay again in the context its viewport now has, for one
  // that was drawn over every viewport until it was given its own. RmlUi
  // can't move a document between contexts, so the old one is closed
  void Rehome(const OverlayModel& Model, const std::string& OverlayName);

 private:
  ContextFinder FindContext;
  std::unordered_map<std::string, Rml::ElementDocument*> Documents;

  // each element drawn, by name, with what it was last given. RmlUi marks a
  // property dirty whenever it is set, even to the value it has, and a dirty
  // size or margin lays the whole document out again: with every health bar
  // and banner synced each frame, that was a full layout per frame per
  // element (the frame rate fell with every unit selected). so only a change
  // is passed on. the element is kept too, as finding one by its id searches
  // the whole document
  struct Mirrored {
    Rml::Element* Element = nullptr;
    // left, top, width and height, in the units they are set in
    float Box[4] = {-1.f, -1.f, -1.f, -1.f};
    std::unordered_map<std::string, std::string> Applied;
    // what an Ellipsis caption was last fitted for: the caption, and its
    // box's width in font sizes (see Fitted)
    std::string FittedCaption;
    float FittedRoom = -1.f;
    std::string FittedShown;
  };
  std::unordered_map<std::string, Mirrored> Mirrors;

  // sets Property on the element, if it changed
  static void Set(Mirrored* Entry, const std::string& Property,
                  const std::string& Value);
  // sets the element's place and size, those of them that changed
  static void SetBox(Mirrored* Entry, const UiElement& Element);
  // sets the text's caption, if it changed, cut to fit if it has Ellipsis
  static void SetCaption(Mirrored* Entry, const UiElement& Element);

  Rml::ElementDocument* DocumentFor(const UiOverlay& Overlay);
  // Name, then everything inside it, so a parent is always there first
  void SyncTree(const OverlayModel& Model, const std::string& Name);
};
