// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <atomic>
#include <string>
#include <vector>

#include "engine/input/InputDevice.h"
#include "engine/render/RenderSystem.h"
#include "engine/ui/UIElement.h"

class GenericLoadingProgress : public UIElement {
 public:
  GenericLoadingProgress(std::string BarName, std::vector<float> Position,
                         std::vector<float> Dimensions,
                         InputDevice* DeviceToAttachTo, int ThreadId);

  void ChangeVisibility(bool Visible) override;
  // placed in its viewport's relative space, which the render side rescales
  // itself
  void MaintainScaling() override {}
  std::vector<std::string> BoundedNames() const override {
    return {TrackName};
  }

  void SetProgress(float Fraction);
  float GetProgress() const;

 private:
  void PushFill(float Fraction) const;

  std::string TrackName;
  std::string FillName;
  std::string OverlayName;

  std::vector<float> Pos{0.f, 0.f};
  std::vector<float> Size{0.f, 0.f};

  std::atomic<float> Progress{0.f};
};
