// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <string>
#include <vector>

#include "ui/UIElement.h"

// a line of text centred on a position, laid out as a button's caption is but
// with nothing drawn round it, and nothing happens when it is pressed
class UILabel : public UIElement {
 public:
  UILabel(std::string LabelName, std::string Text, std::vector<float> Centre,
          int ThreadId);

  void ChangeVisibility(bool Visible) override;
  // fitted on the render side whenever its text or viewport changes
  void MaintainScaling() override {}
  std::vector<std::string> BoundedNames() const override { return {BoxName}; }

  void SetText(std::string NewText) const;

 private:
  void FitToText() const;

  std::string BoxName;
  std::string TextName;
  std::string OverlayName;
  std::vector<float> Centre{0.f, 0.f};
};
