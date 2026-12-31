// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>
#include <vector>

#include "engine/ui/UIElement.h"

// a bordered panel in UiStyle's PopupColour, drawn behind everything else in
// its overlay, groups included: what a popup page sits on. one that Carries
// what is drawn on it is a window, dragged by its margin (OverlayWindowEvent)
class UIBackdrop : public UIElement {
 public:
  // below the deepest group a page could have
  static constexpr int kLayer = -100;
  // a title's top, in from the backdrop's top
  static constexpr float kTitleInsetY = 0.018f;

  // Title, if any, is written across the middle of its top. Depth is the
  // window it makes once it Carries something (OverlayWindowEvent::Depth)
  UIBackdrop(std::string BackdropName, std::vector<float> TopLeft,
             std::vector<float> Size, int ThreadId, std::string Title = "",
             int Depth = 0);

  void ChangeVisibility(bool Visible) override;
  // Members are drawn on it and move with it, which makes it a window
  void Carry(std::vector<std::string> Members) const;
  // rewrites the title it was made with. nothing for one made with none
  void SetTitle(const std::string& Title) const;
  void MaintainScaling() override {}
  std::vector<std::string> BoundedNames() const override { return {BoxName}; }

 private:
  std::string BoxName;
  std::string OverlayName;
  // empty with no title
  std::string TitleName;
  int Depth;
};
