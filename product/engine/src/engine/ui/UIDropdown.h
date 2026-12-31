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

// a button showing the option chosen. pressing it opens the list of options
// under it, drawn over everything else, and pressing one chooses it and
// closes the list, as does pressing anywhere else, which reaches nothing
// under the list. OnChoose is called with the option's index whenever a press
// changes the choice, with QueueForCallback, as a press callback is.
//
// Position is its left edge and the middle of its height. it and each option
// are Width wide, or wider for a caption that needs it. OpensUpward opens
// the list over the button instead, for one at the bottom of the screen
class UIDropdown : public UIElement {
 public:
  UIDropdown(std::string DropdownName, std::vector<std::string> Options,
             std::vector<float> Position, float Width,
             InputDevice* DeviceToRespondTo,
             std::function<void(EventQueue&, size_t)> OnChoose,
             EventQueue* QueueForCallback, int ThreadId,
             bool OpensUpward = false);

  // the list closes whenever it is hidden
  void ChangeVisibility(bool Visible) override;
  void MaintainScaling() override {}
  // the button: the list is over the rest, not part of it
  std::vector<std::string> BoundedNames() const override;

  size_t GetChosen() const;
  // chooses an option without OnChoose being called. one past the last is
  // ignored
  void SetChosen(size_t Index);

  // lists only the options Allowed marks (by index, any past its end left
  // out), in their own order, and chooses the first of them if the one
  // chosen isn't among them. with none allowed, every option is listed
  void Restrict(const std::vector<bool>& Allowed);

  // drawn over everything else, below what pressing outside the list hits
  static constexpr int kCatchLayer = 1;
  static constexpr int kListLayer = 2;

 private:
  // shared with the press callbacks, which the render side calls
  struct DropdownState {
    std::vector<std::string> Options;
    std::atomic<size_t> Chosen{0};
    std::string Overlay;
    std::string Button;
    std::vector<float> Position;
    float Width = 0.f;
    // the list opens over the button instead of under it
    bool Up = false;
    std::vector<std::string> Rows;
    // by option: whether it is listed (Restrict). sized once, as the rows are
    std::vector<std::atomic<bool>> Listed;
    std::string Catcher;
  };
  std::shared_ptr<DropdownState> State;

  // fits Box round its caption, Row rows down the position, or up for a
  // dropdown that opens upward
  static void Fit(const std::string& Box, const DropdownState& Shared,
                  size_t Row);
  static void ShowList(const DropdownState& Shared, bool Shown);
  // fits each listed row under the button, one after another
  static void FitRows(const DropdownState& Shared);
  static void ShowChosen(const DropdownState& Shared);
};
