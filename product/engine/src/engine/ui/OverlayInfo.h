// Copyright (c) 2025 Henry Frodsham
#pragma once

#include <functional>
#include <string>

#include "engine/core/EventQueue.h"
// struct associated with an overlay, tracking if the overlay is hovered and who
// owns it
struct OverlayInfo {
  bool Pressed;
  bool Hovered;
  std::string OwnedByOverlay;

  std::function<void(EventQueue&, float, float)> PressCallBack;

  EventQueue* CallQueue;

  // material to restore on release - defaults to "RED" to match the
  // long-standing button convention (idle red/hover blue/press purple) for
  // any element that doesn't specify its own, e.g. GenericButton's track
  std::string BaseMaterial;

  // whether hover/press should recolour the element. false for things like a
  // slider track, where the material carries meaning of its own
  bool HighlightOnInteraction;

  // whether a press that begins on it holds it until the release, as a
  // slider's handle is held while dragged
  bool Draggable = false;

  OverlayInfo(bool Press, bool Hvr, std::string OwnedOverlay,
             std::string Base = "RED")
      : Pressed(Press),
        Hovered(Hvr),
        OwnedByOverlay(OwnedOverlay),
        PressCallBack(nullptr),
        CallQueue(nullptr),
        BaseMaterial(Base),
        HighlightOnInteraction(true) {}
};
