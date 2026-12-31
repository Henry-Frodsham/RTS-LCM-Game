// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "engine/core/EventQueue.h"
#include "engine/input/InputDevice.h"
#include "engine/ui/UIElement.h"

// a box to type into. pressing it focuses it, showing a blinking caret after
// its text, and pressing anywhere else unfocuses it. while focused, typing
// adds to its text (backspace takes away, enter finishes) and the box grows to
// fit; unfocused it shrinks back to Width, its text cut off there.
//
// the render side owns the focus, as it owns every hit test, and tells this
// what was typed through ChangeCallback, on QueueForCallback as a button's
// press is, and SubmitCallback, if given, when enter finishes it. keyboard
// only for now
class UITextEntry : public UIElement {
 public:
  // Position is the box's top left, and Width its width unfocused, in the
  // viewport's relative space. it is a line of text tall
  UITextEntry(std::string EntryName, std::vector<float> Position, float Width,
              InputDevice* DeviceToRespondTo,
              std::function<void(EventQueue&, const std::string&)>
                  ChangeCallback,
              EventQueue* QueueForCallback, int ThreadId,
              std::string InitialText = "", size_t MaxLength = 64,
              bool DigitsOnly = false,
              std::function<void(EventQueue&, const std::string&)>
                  SubmitCallback = nullptr);

  void ChangeVisibility(bool Visible) override;
  // fitted on the render side whenever its text, focus or viewport changes
  void MaintainScaling() override {}
  std::vector<std::string> BoundedNames() const override { return {BoxName}; }

  // the text as last typed or set
  std::string GetText() const;
  // replaces the text, as if it had been typed. ChangeCallback isn't called
  void SetText(std::string NewText);
  // focuses it, as pressing it would. it must be shown first
  void Focus() const;

 private:
  // shared with the callback the render side calls
  struct EntryState {
    mutable std::mutex Guard;
    std::string Text;
  };
  std::shared_ptr<EntryState> State;
  size_t Longest;

  std::string BoxName;
  std::string TextName;
  std::string OverlayName;
};
