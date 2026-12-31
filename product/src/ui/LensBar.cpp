// Copyright (c) 2026 Henry Frodsham
#include "ui/LensBar.h"

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "engine/render/RenderSystem.h"
#include "engine/ui/UiStyle.h"
#include "render/GlobeEvent.h"

namespace {
// the panel in the very bottom left of the screen, and its one row of
// controls below the title: the caption, the drop down after it and the
// checkbox after that, boxed together in an inner box of their own
constexpr float kLeft = 0.01f;
// the panel's clear of the screen's bottom
constexpr float kBottomClear = 0.008f;
// how far across the row the caption and the drop down take, clear of what
// follows them
constexpr float kLabelSlot = 0.1f;
constexpr float kPickWidth = 0.09f;
// clear between the drop down and the checkbox after it
constexpr float kGap = 0.006f;
// clear between the inner box and the title above it, and under the box
constexpr float kClearY = 0.008f;

// the row across the panel: the caption's slot, the drop down, the clear
// after it and the square checkbox at its end
float RowWidth() {
  const UiStyle& Style = UiStyle::Game();
  return kLabelSlot + kPickWidth + kGap +
         (Style.TextHeight + 2.f * Style.ButtonPaddingY);
}
// the inner box keeps the style's group clear round the row, and the panel
// keeps one group clear between itself and the box's each side
float GroupPad() { return UiStyle::Game().GroupPad(); }
float BarWidth() { return RowWidth() + 4.f * GroupPad(); }
// the row starts two groups in from the panel's left, so the box round it
// sits one group clear of the panel's sides
float RowLeft() { return kLeft + 2.f * GroupPad(); }

// the inner box keeps the style's group clear round the row of controls, so
// the panel is the title's room, a clear, the box, and a clear under it
float BarHeight() {
  const UiStyle& Style = UiStyle::Game();
  const float Controls = Style.TextHeight + 2.f * Style.ButtonPaddingY;
  const float Box = Controls + 2.f * Style.GroupPad();
  return UIBackdrop::kTitleInsetY + Style.TextHeight + kClearY + Box + kClearY;
}

float BarTop() { return 1.f - kBottomClear - BarHeight(); }

// the row's middle, half a control down from the inner box's top, which sits
// clear of the title above it
float RowY() {
  const UiStyle& Style = UiStyle::Game();
  const float Controls = Style.TextHeight + 2.f * Style.ButtonPaddingY;
  return BarTop() + UIBackdrop::kTitleInsetY + Style.TextHeight + kClearY +
         Style.GroupPad() + Controls * 0.5f;
}
}  // namespace

LensBar::LensBar(int ThreadId, std::vector<DepositSpec> Spec)
    : Thread(ThreadId),
      Deposits(std::move(Spec)),
      Bar("lens_bar", {kLeft, BarTop()}, {BarWidth(), BarHeight()}, ThreadId,
          Title(nullptr)) {
  Show(false);
}

std::string LensBar::Title(const DepositSpec* Deposit) {
  return Deposit == nullptr
             ? "Lens"
             : "Lens: " + Deposit->Label + " (dark is poor, bright is rich)";
}

void LensBar::Listen(EventBus& InstanceBus, EventQueue* Inbox,
                     InputDevice* Device) {
  const float Row = RowY();
  Caption = std::make_unique<UILabel>(
      "lens_caption", "Enable lens", std::vector<float>{RowLeft(), Row},
      Thread, 0.f);
  Pick = std::make_unique<UIDropdown>(
      "lens_pick", Options(),
      std::vector<float>{RowLeft() + kLabelSlot, Row}, kPickWidth, Device,
      [](EventQueue& Queue, std::size_t Index) {
        Queue.Enqueue(ChooseLensCommand{static_cast<int32_t>(Index)});
      },
      Inbox, Thread, true);
  Enable = std::make_unique<UICheckbox>(
      "lens_enable",
      std::vector<float>{RowLeft() + kLabelSlot + kPickWidth + kGap, Row},
      Device,
      [](EventQueue& Queue, bool Checked) {
        Queue.Enqueue(SetLensEnabledCommand{Checked});
      },
      Inbox, Thread, Enabled);
  // the members are built first, so the inner box can be made round them
  Group = std::make_unique<UIGroupedBoundBox>(
      "lens_group",
      std::vector<const UIElement*>{Caption.get(), Pick.get(), Enable.get()},
      Thread);
  Caption->ChangeVisibility(Open);
  Pick->ChangeVisibility(Open);
  Enable->ChangeVisibility(Open);
  Group->ChangeVisibility(Open);
  InstanceBus.Subscribe<SetLensEnabledCommand>(
      [this](const SetLensEnabledCommand& Command) {
        SetEnabled(Command.Enabled);
      });
  InstanceBus.Subscribe<ChooseLensCommand>(
      [this](const ChooseLensCommand& Command) { Choose(Command.Deposit); });
}

void LensBar::SetEnabled(bool On) {
  Enabled = On;
  Apply();
}

void LensBar::Choose(int32_t Deposit) {
  if (Deposit >= 0 && static_cast<std::size_t>(Deposit) < Deposits.size()) {
    Chosen = static_cast<std::size_t>(Deposit);
    // picking a lens from the drop down turns it on with it
    Enabled = true;
  }
  Apply();
}

void LensBar::Apply() {
  const bool On = Enabled && !Deposits.empty();
  if (Enable) {
    Enable->SetChecked(Enabled);
  }
  Bar.SetTitle(Title(On ? &Deposits[Chosen] : nullptr));
  RenderSystem::GetInstance().RenderQueue->Enqueue(
      SetLensEvent(On ? static_cast<int32_t>(Chosen) : -1));
}

void LensBar::Show(bool Visible) {
  Open = Visible;
  Bar.ChangeVisibility(Visible);
  if (Caption) Caption->ChangeVisibility(Visible);
  if (Pick) Pick->ChangeVisibility(Visible);
  if (Enable) Enable->ChangeVisibility(Visible);
  if (Group) Group->ChangeVisibility(Visible);
  // hidden is off, and the checkbox goes out with it
  if (!Visible) SetEnabled(false);
}

int32_t LensBar::Active() const {
  const bool On = Enabled && !Deposits.empty();
  return On ? static_cast<int32_t>(Chosen) : -1;
}

std::vector<std::string> LensBar::Options() const {
  std::vector<std::string> Names;
  Names.reserve(Deposits.size());
  for (const DepositSpec& Deposit : Deposits) {
    Names.push_back(Deposit.Label);
  }
  return Names;
}
