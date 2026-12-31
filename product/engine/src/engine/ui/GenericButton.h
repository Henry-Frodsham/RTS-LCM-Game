// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <functional>
#include <string>
#include <vector>

#include "engine/input/InputDevice.h"
#include "engine/render/RenderSystem.h"
#include "engine/ui/UIElement.h"

// a labelled box that runs a callback when it is pressed. the box is never
// given a size of its own - it is sized around its caption and centred on the
// position it was built with, so a longer label widens the button instead of
// spilling out of it. AnchorX moves what is centred across: 0 puts its left
// edge on the position, so it grows to the right. a PaddingY below none
// is the style's. the box is never narrower than MinWidth, its caption
// centred in it, so a column of buttons can be one width
class GenericButton : public UIElement {
 public:
  GenericButton(std::string ButtonName, std::string ButtonText,
                std::vector<float> Position, InputDevice* DeviceToRespondTo,
                std::function<void(EventQueue&, float, float)> PressCallback,
                EventQueue* QueueForCallBack, int ThreadId,
                float AnchorX = 0.5f, float PaddingY = -1.f, int Layer = 0,
                float MinimumWidth = 0.f);
  void ChangeVisibility(bool Visible) override;
  void MaintainScaling() override;
  std::vector<std::string> BoundedNames() const override { return {BoxName}; }

  // replace the caption, and let the box resize around it. a button whose
  // label is the value it holds - a setting that is on or off - has no other
  // way to show that the value changed
  void SetText(std::string NewText) const;
  // recolours the box, which it returns to once no longer pointed at
  void SetColour(const std::string& Material) const;

 private:
  void FitToText() const;

  std::string BoxName;
  std::string TextName;
  std::string OverlayName;

  std::vector<float> Centre{0.f, 0.f};
  float AnchorX = 0.5f;
  float PadY = 0.f;
  float MinWidth = 0.f;
};
