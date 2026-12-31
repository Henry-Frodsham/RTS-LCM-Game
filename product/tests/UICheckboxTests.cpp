// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "engine/core/EventQueue.h"
#include "engine/input/InputCommand.h"
#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayController.h"
#include "engine/ui/UICheckbox.h"

// a checkbox shows whether a setting is on: a tick in a small square, and
// an empty box when it is off. pressing it flips the state and reports the
// new one

namespace {
OverlayController& Controller() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  return *RS.GetOverlayController();
}

struct Checkbox {
  OverlayController& Control = Controller();
  RenderSystem& RS = RenderSystem::GetInstance();
  int Thread;
  std::string Prefix;
  EventQueue Queue;
  std::vector<bool> Flips;
  UICheckbox Element;

  explicit Checkbox(int ThreadId, bool Checked = false)
      : Thread(ThreadId),
        Prefix("T" + std::to_string(ThreadId)),
        Element(Prefix + "_box", {0.3f, 0.3f}, nullptr,
                [this](EventQueue&, bool Now) { Flips.push_back(Now); },
                &Queue, ThreadId, Checked) {
    RS.RenderQueue->Dispatch();
  }
  ~Checkbox() { RS.RenderQueue->Reset(); }

  const UiElement& Find(const std::string& Name) const {
    const UiElement* Found = Control.GetModel().Find(
        Prefix + Name + "_" + std::to_string(Thread));
    REQUIRE(Found != nullptr);
    return *Found;
  }
  const UiElement& Tick() const { return Find("_box_tick"); }
  void Press() {
    const UiElement& Box = Find("_box");
    const float X = Box.Left + Box.Width * 0.5f;
    const float Y = Box.Top + Box.Height * 0.5f;
    Control.OverlayPressedCheck(
        PressActionCommand(ActionContext(X, Y, true, Thread, nullptr), false));
    Control.OverlayPressedCheck(
        PressActionCommand(ActionContext(X, Y, false, Thread, nullptr), true));
    RS.RenderQueue->Dispatch();
  }
};
}  // namespace

TEST_CASE("UICheckbox - it starts unchecked, an empty square big enough to "
          "press, and a press checks it and reports it") {
  Checkbox Off(2980);
  CHECK_FALSE(Off.Element.IsChecked());
  CHECK_EQ(Off.Tick().Caption, "");
  const UiElement& Box = Off.Find("_box");
  CHECK_GT(Box.Width, 0.f);
  // a perfect square, empty and ticked alike
  CHECK(Box.Width == doctest::Approx(Box.Height));

  Off.Press();
  CHECK(Off.Element.IsChecked());
  CHECK_EQ(Off.Tick().Caption, "\xE2\x9C\x93");
  const UiElement& Ticked = Off.Find("_box");
  CHECK(Ticked.Width == doctest::Approx(Ticked.Height));
  CHECK(Off.Flips == std::vector<bool>{true});
}

TEST_CASE("UICheckbox - a second press unchecks it, and each press reports "
          "only once") {
  Checkbox Off(2981);
  Off.Press();
  Off.Press();
  CHECK_FALSE(Off.Element.IsChecked());
  CHECK_EQ(Off.Tick().Caption, "");
  CHECK(Off.Flips == std::vector<bool>{true, false});
}

TEST_CASE("UICheckbox - one made checked shows its tick, and SetChecked "
          "shows a state without reporting it") {
  Checkbox On(2982, true);
  CHECK(On.Element.IsChecked());
  CHECK_EQ(On.Tick().Caption, "\xE2\x9C\x93");

  On.Element.SetChecked(false);
  On.RS.RenderQueue->Dispatch();
  CHECK_FALSE(On.Element.IsChecked());
  CHECK_EQ(On.Tick().Caption, "");
  CHECK(On.Flips.empty());

  // setting it to what it shows does nothing
  On.Element.SetChecked(false);
  On.RS.RenderQueue->Dispatch();
  CHECK_EQ(On.Tick().Caption, "");
  CHECK(On.Flips.empty());
}

TEST_CASE("UICheckbox - hiding it hides its box and tick, and showing it "
          "again keeps its state") {
  Checkbox Off(2983);
  Off.Press();
  Off.Element.ChangeVisibility(false);
  Off.RS.RenderQueue->Dispatch();
  CHECK_FALSE(Off.Find("_box").Visible);
  CHECK_FALSE(Off.Tick().Visible);
  Off.Element.ChangeVisibility(true);
  Off.RS.RenderQueue->Dispatch();
  CHECK(Off.Find("_box").Visible);
  CHECK(Off.Tick().Visible);
  CHECK(Off.Element.IsChecked());
}
