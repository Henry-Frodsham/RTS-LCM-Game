// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "core/EventBus.h"
#include "core/EventQueue.h"
#include "input/InputDevice.h"
#include "sim/Deposits.h"
#include "ui/GenericButton.h"
#include "ui/UIBackdrop.h"

// a lens button, pressed on the main thread, as it reaches the instance's
// inbox: the lens on that deposit (an index into the bar's), or off if it
// already is
struct ToggleLensCommand {
  int32_t Deposit = -1;
};

// the lens bar along the bottom middle of the screen: a button for each
// deposit, which colours the globe by how rich its ground is in that resource
// (SetLensEvent) until pressed again or another is. its title says which
// lens is on, and how to read it
class LensBar {
 public:
  LensBar(int ThreadId, std::vector<DepositSpec> Deposits);

  // builds the buttons, which press into Inbox and are answered on
  // InstanceBus. the bar has none until then
  void Listen(EventBus& InstanceBus, EventQueue* Inbox, InputDevice* Device);

  // the lens on Deposit, or off if it is on that one already or Deposit is
  // none of the bar's. the render side is told
  void Toggle(int32_t Deposit);
  // shows the bar in the game and hides it elsewhere, with the lens off
  void Show(bool Visible);

  // the bar's deposit the lens is on, or -1
  int32_t Active() const { return Lens; }
  bool IsVisible() const { return Open; }

  // the bar's title with Deposit's lens on, or with none
  static std::string Title(const DepositSpec* Deposit);

 private:
  int Thread;
  std::vector<DepositSpec> Deposits;
  UIBackdrop Bar;
  std::vector<std::unique_ptr<GenericButton>> Buttons;
  int32_t Lens = -1;
  bool Open = false;
};
