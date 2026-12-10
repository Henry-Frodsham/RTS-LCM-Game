// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <RmlUi/Core.h>

#include <functional>
#include <string>
#include <unordered_map>

#include "ui/OverlayModel.h"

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

  // the element mirroring Name, or null
  Rml::Element* Find(const OverlayModel& Model, const std::string& Name) const;

  // draws the overlay again in the context its viewport now has, for one
  // that was drawn over every viewport until it was given its own. RmlUi
  // can't move a document between contexts, so the old one is closed
  void Rehome(const OverlayModel& Model, const std::string& OverlayName);

 private:
  ContextFinder FindContext;
  std::unordered_map<std::string, Rml::ElementDocument*> Documents;

  Rml::ElementDocument* DocumentFor(const UiOverlay& Overlay);
  // Name, then everything inside it, so a parent is always there first
  void SyncTree(const OverlayModel& Model, const std::string& Name);
};
