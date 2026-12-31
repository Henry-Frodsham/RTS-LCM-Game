// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>
#include <vector>

#include "engine/ui/UIElement.h"

// a line of text on a position, laid out as a button's caption is but with
// nothing drawn round it, and nothing happens when it is pressed. AnchorX is
// where across the text the position is: 0.5 centres it, 0 starts it there
// so a longer text grows rightwards. TextColour is a UI colour's name or hex
class UILabel : public UIElement {
 public:
  UILabel(std::string LabelName, std::string Text, std::vector<float> Centre,
          int ThreadId, float AnchorX = 0.5f,
          std::string TextColour = "WHITE");

  void ChangeVisibility(bool Visible) override;
  // fitted on the render side whenever its text or viewport changes
  void MaintainScaling() override {}
  std::vector<std::string> BoundedNames() const override { return {BoxName}; }

  void SetText(std::string NewText) const;
  // to a UI colour's name or hex, WHITE the style's own, as it is made with
  void SetColour(const std::string& Colour) const;
  void MoveTo(std::vector<float> Position);

 private:
  void FitToText() const;

  std::string BoxName;
  std::string TextName;
  std::string OverlayName;
  std::vector<float> Centre{0.f, 0.f};
  float Anchor;
};
