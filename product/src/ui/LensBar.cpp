// Copyright (c) 2026 Henry Frodsham
#include "ui/LensBar.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "render/GlobeEvent.h"
#include "render/RenderSystem.h"

namespace {
// the bar's room along the bottom, clear of the city tab's and caravan
// panel's side of the screen, and each button's slot in it
constexpr float kSlotWidth = 0.07f;
constexpr float kBarTop = 0.915f;
constexpr float kBarHeight = 0.075f;
constexpr float kBarMargin = 0.01f;
// the row of buttons, down the bar from its top
constexpr float kButtonRow = 0.055f;

float BarWidth(std::size_t Count) {
  return std::max(static_cast<float>(Count) * kSlotWidth, 0.2f) +
         2.f * kBarMargin;
}
}  // namespace

LensBar::LensBar(int ThreadId, std::vector<DepositSpec> Spec)
    : Thread(ThreadId),
      Deposits(std::move(Spec)),
      Bar("lens_bar", {0.5f - BarWidth(Deposits.size()) * 0.5f, kBarTop},
          {BarWidth(Deposits.size()), kBarHeight}, ThreadId, Title(nullptr)) {
  Show(false);
}

std::string LensBar::Title(const DepositSpec* Deposit) {
  return Deposit == nullptr
             ? "Lens"
             : "Lens: " + Deposit->Label + " (dark is poor, bright is rich)";
}

void LensBar::Listen(EventBus& InstanceBus, EventQueue* Inbox,
                     InputDevice* Device) {
  const float Left = 0.5f - BarWidth(Deposits.size()) * 0.5f + kBarMargin;
  for (std::size_t i = 0; i < Deposits.size(); ++i) {
    const int32_t Which = static_cast<int32_t>(i);
    Buttons.push_back(std::make_unique<GenericButton>(
        "lens_button_" + std::to_string(i), Deposits[i].Label,
        std::vector<float>{Left + kSlotWidth * (static_cast<float>(i) + 0.5f),
                           kBarTop + kButtonRow},
        Device,
        [Which](EventQueue& Queue, float, float) {
          Queue.Enqueue(ToggleLensCommand{Which});
        },
        Inbox, Thread));
    Buttons.back()->ChangeVisibility(Open);
  }
  InstanceBus.Subscribe<ToggleLensCommand>(
      [this](const ToggleLensCommand& Command) { Toggle(Command.Deposit); });
}

void LensBar::Toggle(int32_t Deposit) {
  const bool Known =
      Deposit >= 0 && static_cast<std::size_t>(Deposit) < Deposits.size();
  Lens = Known && Deposit != Lens ? Deposit : -1;
  Bar.SetTitle(Title(Lens >= 0 ? &Deposits[static_cast<std::size_t>(Lens)]
                               : nullptr));
  RenderSystem::GetInstance().RenderQueue->Enqueue(SetLensEvent(Lens));
}

void LensBar::Show(bool Visible) {
  Open = Visible;
  Bar.ChangeVisibility(Visible);
  for (const auto& Button : Buttons) Button->ChangeVisibility(Visible);
  if (!Visible && Lens >= 0) Toggle(Lens);
}
