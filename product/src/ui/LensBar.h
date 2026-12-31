// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/input/InputDevice.h"
#include "engine/ui/UIBackdrop.h"
#include "engine/ui/UICheckbox.h"
#include "engine/ui/UIDropdown.h"
#include "engine/ui/UIGroupedBoundBox.h"
#include "engine/ui/UILabel.h"
#include "sim/Deposits.h"

// the checkbox's answer, pressed on the main thread, as it reaches the
// instance's inbox: whether the lens is on
struct SetLensEnabledCommand {
  bool Enabled = false;
};

// the drop down's answer: the deposit its option names, or one the panel
// has none of, which leaves the choice as it is. a choice it has turns the
// lens on with it
struct ChooseLensCommand {
  int32_t Deposit = -1;
};

// the lens panel in the very bottom left of the screen: an "enable lens"
// checkbox, which colours the globe by how rich its ground is in the
// deposit the drop down beside it names (SetLensEvent), and that drop down
// to choose the deposit with, which turns the lens on with what it names.
// the row of caption, drop down and checkbox is boxed together in an inner
// box of the panel. its title says which lens is on, and how to read it
class LensBar {
 public:
  LensBar(int ThreadId, std::vector<DepositSpec> Deposits);

  // builds the caption, drop down and checkbox, and the inner box round
  // them, which press into Inbox and are answered on InstanceBus. the panel
  // has none until then
  void Listen(EventBus& InstanceBus, EventQueue* Inbox, InputDevice* Device);

  // puts the lens on the chosen deposit, or out. the render side is told
  void SetEnabled(bool Enabled);
  // puts the lens on Deposit, turning it on when the panel has that
  // deposit, and leaving things as they are when it has none of it
  void Choose(int32_t Deposit);
  // shows the panel in the game and hides it elsewhere, with the lens out
  void Show(bool Visible);

  // the deposit's lens on, or -1 when it is out or the panel has no
  // deposits
  int32_t Active() const;
  bool IsVisible() const { return Open; }

  // the panel's title with Deposit's lens on, or with none
  static std::string Title(const DepositSpec* Deposit);

 private:
  // puts the lens where Enabled and Chosen say, and keeps the checkbox
  // showing Enabled
  void Apply();
  // the deposits' labels, for the drop down's options
  std::vector<std::string> Options() const;

  int Thread;
  std::vector<DepositSpec> Deposits;
  UIBackdrop Bar;
  std::unique_ptr<UILabel> Caption;
  std::unique_ptr<UIDropdown> Pick;
  std::unique_ptr<UICheckbox> Enable;
  // the inner box round the row of controls
  std::unique_ptr<UIGroupedBoundBox> Group;
  bool Enabled = false;
  std::size_t Chosen = 0;
  bool Open = false;
};
