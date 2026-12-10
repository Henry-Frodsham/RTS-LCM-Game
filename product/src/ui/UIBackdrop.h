// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>
#include <vector>

#include "ui/UIElement.h"

// a bordered panel in UiStyle's PopupColour, drawn behind everything else in
// its overlay, groups included: what a popup page sits on
class UIBackdrop : public UIElement {
 public:
  // below the deepest group a page could have
  static constexpr int kLayer = -100;

  UIBackdrop(std::string BackdropName, std::vector<float> TopLeft,
             std::vector<float> Size, int ThreadId);

  void ChangeVisibility(bool Visible) override;
  void MaintainScaling() override {}
  std::vector<std::string> BoundedNames() const override { return {BoxName}; }

 private:
  std::string BoxName;
  std::string OverlayName;
};
