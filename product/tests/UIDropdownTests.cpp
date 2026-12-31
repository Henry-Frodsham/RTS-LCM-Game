// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "engine/core/EventQueue.h"
#include "engine/input/InputCommand.h"
#include "engine/render/RenderSystem.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/OverlayController.h"
#include "engine/ui/UIDropdown.h"
#include "engine/ui/UiStyle.h"

// a dropdown shows its choice. pressed, it opens its options under it, over
// everything else, and a press on one chooses it; a press anywhere else
// closes the list, and reaches nothing under it

namespace {
OverlayController& Controller() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  return *RS.GetOverlayController();
}

struct Dropdown {
  OverlayController& Control = Controller();
  RenderSystem& RS = RenderSystem::GetInstance();
  int Thread;
  std::string Prefix;
  EventQueue Queue;
  std::vector<size_t> Chosen;
  int BehindPresses = 0;
  // a button where the list opens, built before the dropdown
  GenericButton Behind;
  UIDropdown Element;

  explicit Dropdown(int ThreadId, bool OpensUpward = false)
      : Thread(ThreadId),
        Prefix("T" + std::to_string(ThreadId)),
        Behind((RS.RenderQueue->Reset(), Prefix + "_behind"), "under",
               {0.35f, 0.335f}, nullptr,
               [this](EventQueue&, float, float) { ++BehindPresses; },
               &Queue, ThreadId),
        Element(Prefix + "_mode", {"local game", "online: host"},
                {0.3f, 0.3f}, 0.2f, nullptr,
                [this](EventQueue&, size_t Index) { Chosen.push_back(Index); },
                &Queue, ThreadId, OpensUpward) {
    RS.RenderQueue->Dispatch();
  }
  ~Dropdown() { RS.RenderQueue->Reset(); }

  const UiElement& Find(const std::string& Name) const {
    const UiElement* Found = Control.GetModel().Find(
        Prefix + Name + "_" + std::to_string(Thread));
    REQUIRE(Found != nullptr);
    return *Found;
  }
  const UiElement& Row(size_t Index) const {
    return Find("_mode_option" + std::to_string(Index));
  }
  bool Open() const { return Row(0).Visible; }
  // the middle of a box
  void PressOn(const UiElement& Box) {
    Press(Box.Left + Box.Width * 0.5f, Box.Top + Box.Height * 0.5f);
  }
  void Press(float X, float Y) {
    Control.OverlayPressedCheck(PressActionCommand(
        ActionContext(X, Y, true, Thread, nullptr), false));
    Control.OverlayPressedCheck(PressActionCommand(
        ActionContext(X, Y, false, Thread, nullptr), true));
    RS.RenderQueue->Dispatch();
  }
};
}  // namespace

TEST_CASE("UIDropdown - it shows its choice, and opens its options under "
          "it, as wide as it, drawn over everything else") {
  Dropdown D(2965);
  const UiElement& Button = D.Find("_mode");
  CHECK_EQ(D.Control.GetModel().Find(Button.Children[0])->Caption,
           "local game \xE2\x96\xBE");
  CHECK(D.Element.BoundedNames() ==
        std::vector<std::string>{"T2965_mode_2965"});
  CHECK_GE(Button.Width, 0.2f);
  CHECK(Button.Left == doctest::Approx(0.3f));
  CHECK_FALSE(D.Open());

  D.PressOn(Button);
  REQUIRE(D.Open());
  for (size_t Index = 0; Index < 2; ++Index) {
    const UiElement& Row = D.Row(Index);
    CHECK_GE(Row.Width, 0.2f);
    CHECK(Row.Left == doctest::Approx(0.3f));
    CHECK_EQ(Row.Layer, UIDropdown::kListLayer);
    CHECK(Row.Top == doctest::Approx(Button.Top + Button.Height *
                                                      static_cast<float>(
                                                          Index + 1)));
  }
  CHECK(D.Chosen.empty());
}

TEST_CASE("UIDropdown - a press on an option chooses it and closes the list, "
          "and only a new choice is reported") {
  Dropdown D(2966);
  D.PressOn(D.Find("_mode"));
  D.PressOn(D.Row(1));
  CHECK_FALSE(D.Open());
  CHECK(D.Chosen == std::vector<size_t>{1});
  CHECK_EQ(D.Element.GetChosen(), 1u);
  const UiElement& Button = D.Find("_mode");
  CHECK_EQ(D.Control.GetModel().Find(Button.Children[0])->Caption,
           "online: host \xE2\x96\xBE");

  D.PressOn(Button);
  D.PressOn(D.Row(1));
  CHECK(D.Chosen == std::vector<size_t>{1});
  // the button under the list was never pressed through it
  CHECK_EQ(D.BehindPresses, 0);
}

TEST_CASE("UIDropdown - a press outside the list, or on its button again, "
          "closes it without choosing, and reaches nothing under it") {
  Dropdown D(2967);
  const UiElement& Behind = D.Find("_behind");
  D.PressOn(Behind);
  REQUIRE_EQ(D.BehindPresses, 1);

  D.PressOn(D.Find("_mode"));
  REQUIRE(D.Open());
  D.Press(0.9f, 0.9f);
  CHECK_FALSE(D.Open());
  D.PressOn(D.Find("_mode"));
  D.PressOn(D.Find("_mode"));
  CHECK_FALSE(D.Open());
  CHECK(D.Chosen.empty());
  CHECK_EQ(D.BehindPresses, 1);

  // closed, what is under it is pressed again
  D.PressOn(Behind);
  CHECK_EQ(D.BehindPresses, 2);
}

TEST_CASE("UIDropdown - one that opens upward opens its options over its "
          "button, for one at the bottom of the screen") {
  Dropdown D(2984, true);
  const UiElement& Button = D.Find("_mode");
  D.PressOn(Button);
  REQUIRE(D.Open());
  for (size_t Index = 0; Index < 2; ++Index) {
    const UiElement& Row = D.Row(Index);
    CHECK_LT(Row.Top, Button.Top);
    CHECK_EQ(Row.Top - Button.Top,
             doctest::Approx(-Button.Height *
                             static_cast<float>(Index + 1)));
  }
  D.PressOn(D.Row(1));
  CHECK(D.Chosen == std::vector<size_t>{1});
}

TEST_CASE("UIDropdown - set, it shows the choice without reporting it; one "
          "it hasn't is ignored, and hiding it closes the list") {
  Dropdown D(2968);
  D.Element.SetChosen(1);
  D.Element.SetChosen(2);
  D.RS.RenderQueue->Dispatch();
  CHECK_EQ(D.Element.GetChosen(), 1u);
  CHECK(D.Chosen.empty());
  const UiElement& Button = D.Find("_mode");
  CHECK_EQ(D.Control.GetModel().Find(Button.Children[0])->Caption,
           "online: host \xE2\x96\xBE");

  D.PressOn(Button);
  REQUIRE(D.Open());
  D.Element.ChangeVisibility(false);
  D.RS.RenderQueue->Dispatch();
  CHECK_FALSE(D.Open());
  CHECK_FALSE(Button.Visible);
  D.Element.ChangeVisibility(true);
  D.RS.RenderQueue->Dispatch();
  CHECK(Button.Visible);
  CHECK_FALSE(D.Open());
}

TEST_CASE("UIDropdown - restricted, it lists only the options allowed, one "
          "under another, and chooses the first of them") {
  Dropdown D(2985);
  D.Element.Restrict({false, true});
  D.RS.RenderQueue->Dispatch();
  CHECK_EQ(D.Element.GetChosen(), 1u);
  const UiElement& Button = D.Find("_mode");
  D.PressOn(Button);
  CHECK_FALSE(D.Row(0).Visible);
  REQUIRE(D.Row(1).Visible);
  // in the first row's place
  CHECK(D.Row(1).Top == doctest::Approx(Button.Top + Button.Height));
  D.Press(0.9f, 0.9f);

  // a choice that stays allowed is kept, and with none allowed all are listed
  D.Element.Restrict({true, true});
  D.RS.RenderQueue->Dispatch();
  CHECK_EQ(D.Element.GetChosen(), 1u);
  D.Element.Restrict({});
  D.RS.RenderQueue->Dispatch();
  D.PressOn(Button);
  CHECK(D.Row(0).Visible);
  CHECK(D.Row(1).Visible);
  CHECK(D.Chosen.empty());
}
