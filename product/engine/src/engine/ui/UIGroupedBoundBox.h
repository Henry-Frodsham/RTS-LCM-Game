// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>
#include <vector>

#include "engine/ui/UIElement.h"

// a background behind other UI elements, of any kind, sized to enclose them
// with twice a button's side padding clear on every side. the render side
// keeps it round them as they move, resize, show and hide (OverlayGroupEvent).
//
// a group may hold other groups: the settings for one thing boxed together,
// and those boxes boxed together as the page. each level out is drawn further
// behind, in the next of UiStyle's GroupColours, and padded clear of the box
// inside it, so a box's edge never meets that of one it encloses.
//
// the members must be built first, for the same player
class UIGroupedBoundBox : public UIElement {
 public:
  UIGroupedBoundBox(std::string GroupName,
                    const std::vector<const UIElement*>& Members,
                    int ThreadId, int Raise = 0);

  void ChangeVisibility(bool Visible) override;
  // refitted on the render side whenever its members change
  void MaintainScaling() override {}
  std::vector<std::string> BoundedNames() const override { return {BoxName}; }

 private:
  std::string BoxName;
  std::string OverlayName;
};
