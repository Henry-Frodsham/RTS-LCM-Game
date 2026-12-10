// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "input/ActionCommand.h"
#include "input/SharedInputEvent.h"
#include "render/RenderSystem.h"
#include "ui/OverlayController.h"
#include "ui/UIBackdrop.h"
#include "ui/UILabel.h"
#include "ui/UiStyle.h"

// a label is text with nothing drawn round it that nothing happens to when
// pointed at or pressed. a backdrop is what a popup page is drawn on, behind
// everything else in its overlay

namespace {
OverlayController& Controller() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  return *RS.GetOverlayController();
}
}  // namespace

TEST_CASE("UILabel - its text is centred on its position, with no fill or "
          "border, and pointing at it changes nothing") {
  OverlayController& Control = Controller();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Reset();
  const int Thread = 963;
  UILabel Label("T963_status", "local game", {0.5f, 0.2f}, Thread);
  CHECK(Label.BoundedNames() == std::vector<std::string>{"T963_status_963"});
  RS.RenderQueue->Dispatch();

  const OverlayModel& Model = Control.GetModel();
  const UiElement* Box = Model.Find("T963_status_963");
  const UiElement* Text = Model.Find("T963_status_text_963");
  REQUIRE(Box != nullptr);
  REQUIRE(Text != nullptr);
  CHECK_EQ(Text->Caption, "local game");
  CHECK_FALSE(Box->Bordered);
  CHECK_EQ(Box->Material, "#00000000");
  CHECK_GT(Box->Width, 0.f);
  CHECK(Box->Left + Box->Width * 0.5f == doctest::Approx(0.5f));

  Control.OverlayCursorCheck(
      CursorMovementEvent({0.5f, 0.2f}, {0.5f, 0.2f}, Thread, nullptr));
  Control.OverlayPressedCheck(PressActionCommand(
      ActionContext(0.5f, 0.2f, true, Thread, nullptr), false));
  CHECK_EQ(Box->Material, "#00000000");

  // a longer caption widens it about the same centre
  const float Before = Box->Width;
  Label.SetText("hosting on port 7777: 1 of up to 4 machines are in");
  RS.RenderQueue->Dispatch();
  CHECK_GT(Box->Width, Before);
  CHECK(Box->Left + Box->Width * 0.5f == doctest::Approx(0.5f));

  Label.ChangeVisibility(false);
  RS.RenderQueue->Dispatch();
  CHECK_FALSE(Box->Visible);
  CHECK_FALSE(Text->Visible);
  RS.RenderQueue->Reset();
}

TEST_CASE("UILabel - anchored at 0 its text starts at its position and "
          "grows rightwards, and it can be moved") {
  OverlayController& Control = Controller();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Reset();
  UILabel Label("T965_seat", "Player 1", {0.5f, 0.3f}, 965, 0.f);
  RS.RenderQueue->Dispatch();

  const UiElement* Box = Control.GetModel().Find("T965_seat_965");
  REQUIRE(Box != nullptr);
  CHECK(Box->Left == doctest::Approx(0.5f));
  const float Before = Box->Width;
  Label.SetText("- Player 2: machine 2, keyboard and mouse");
  RS.RenderQueue->Dispatch();
  CHECK_GT(Box->Width, Before);
  CHECK(Box->Left == doctest::Approx(0.5f));

  Label.MoveTo({0.53f, 0.4f});
  RS.RenderQueue->Dispatch();
  CHECK(Box->Left == doctest::Approx(0.53f));
  CHECK(Box->Top + Box->Height * 0.5f == doctest::Approx(0.4f));
  // too few values to be a position: it stays put
  Label.MoveTo({0.9f});
  RS.RenderQueue->Dispatch();
  CHECK(Box->Left == doctest::Approx(0.53f));
  RS.RenderQueue->Reset();
}

TEST_CASE("UIBackdrop - a bordered panel in the popup colour, behind every "
          "group") {
  OverlayController& Control = Controller();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Reset();
  UIBackdrop Popup("T964_popup", {0.1f, 0.2f}, {0.8f, 0.6f}, 964);
  RS.RenderQueue->Dispatch();

  const UiElement* Box = Control.GetModel().Find("T964_popup_964");
  REQUIRE(Box != nullptr);
  CHECK(Box->Bordered);
  CHECK_EQ(Box->Material, UiStyle::Game().PopupColour);
  CHECK_EQ(Box->Left, 0.1f);
  CHECK_EQ(Box->Top, 0.2f);
  CHECK_EQ(Box->Width, 0.8f);
  CHECK_EQ(Box->Height, 0.6f);
  // deeper than any group a page could have
  CHECK_LT(Box->Layer, -10);

  Popup.ChangeVisibility(false);
  RS.RenderQueue->Dispatch();
  CHECK_FALSE(Box->Visible);
  RS.RenderQueue->Reset();
}
