// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <atomic>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "engine/core/EventQueue.h"
#include "engine/input/InputDevice.h"
#include "engine/ui/UIElement.h"

// a small square that shows whether a setting is on: a tick in it when it
// is, an empty box when it isn't. pressing it flips the state, and OnFlip
// is called with the new one, with QueueForCallback, as a press callback
// is. Position is its left edge and the middle of its height
class UICheckbox : public UIElement {
 public:
  UICheckbox(std::string CheckboxName, std::vector<float> Position,
             InputDevice* DeviceToRespondTo,
             std::function<void(EventQueue&, bool)> OnFlip,
             EventQueue* QueueForCallback, int ThreadId, bool Checked = false);

  void ChangeVisibility(bool Visible) override;
  // fitted on the render side whenever its tick or viewport changes
  void MaintainScaling() override {}
  std::vector<std::string> BoundedNames() const override {
    return {State->Box};
  }

  bool IsChecked() const;
  // flips the state without OnFlip being called
  void SetChecked(bool Checked);

 private:
  // shared with the press callback, which the render side calls
  struct CheckboxState {
    std::string Overlay;
    std::string Box;
    std::string Tick;
    std::vector<float> Position;
    std::atomic<bool> Checked{false};
  };
  std::shared_ptr<CheckboxState> State;

  static void ShowTick(const CheckboxState& Shared);
};
