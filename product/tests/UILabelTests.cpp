// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <set>
#include <string>
#include <vector>

#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/input/InputCommand.h"
#include "engine/input/SharedInputEvent.h"
#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayController.h"
#include "engine/ui/UIBackdrop.h"
#include "engine/ui/UILabel.h"
#include "engine/ui/UiStyle.h"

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

TEST_CASE("UILabel - its text is drawn in the colour it is given, and the "
          "style's without one") {
  OverlayController& Control = Controller();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Reset();
  UILabel Coloured("T964_hint", "hint", {0.5f, 0.2f}, 964, 0.5f, "#A0A0A0");
  UILabel Plain("T964_plain", "plain", {0.5f, 0.3f}, 964);
  Coloured.SetText("another");
  RS.RenderQueue->Dispatch();
  CHECK_EQ(Control.GetModel().Find("T964_hint_text_964")->TextColour,
           "#A0A0A0");
  CHECK_EQ(Control.GetModel().Find("T964_plain_text_964")->TextColour, "");
  // and can be given another, or the style's back
  Plain.SetColour("#40FF40");
  Coloured.SetColour("WHITE");
  RS.RenderQueue->Dispatch();
  CHECK_EQ(Control.GetModel().Find("T964_plain_text_964")->TextColour,
           "#40FF40");
  CHECK_EQ(Control.GetModel().Find("T964_hint_text_964")->TextColour, "");
  RS.RenderQueue->Reset();
}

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

TEST_CASE("UIBackdrop - a title is written across the middle of its top, "
          "shown and hidden with it, and one with none has no title") {
  OverlayController& Control = Controller();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Reset();
  UIBackdrop Titled("T3966_popup", {0.1f, 0.2f}, {0.6f, 0.5f}, 3966,
                    "Market");
  UIBackdrop Plain("T3966_plain", {0.1f, 0.2f}, {0.6f, 0.5f}, 3966);
  RS.RenderQueue->Dispatch();

  const OverlayModel& Model = Control.GetModel();
  const UiElement* Title = Model.Find("T3966_popup_title_3966");
  REQUIRE(Title != nullptr);
  CHECK_EQ(Title->Caption, "Market");
  CHECK_EQ(Title->Parent, "T3966_popup_3966");
  CHECK(Title->Centred);
  CHECK(Title->Left == doctest::Approx(0.3f));
  CHECK_LT(Title->Top, 0.1f);
  CHECK(Model.Find("T3966_plain_title_3966") == nullptr);

  Titled.ChangeVisibility(false);
  RS.RenderQueue->Dispatch();
  CHECK_FALSE(Title->Visible);
  Titled.ChangeVisibility(true);
  RS.RenderQueue->Dispatch();
  CHECK(Title->Visible);
  RS.RenderQueue->Reset();
}

namespace {
// a held press at X, Y, moved by DX, DY, then let go there
void Drag(int Thread, float X, float Y, float DX, float DY) {
  OverlayController& Control = Controller();
  Control.OverlayPressedCheck(PressActionCommand(
      ActionContext(X, Y, true, Thread, nullptr), false));
  Control.OverlayPressedCheck(PressActionCommand(
      ActionContext(X + DX, Y + DY, true, Thread, nullptr), false));
  Control.OverlayPressedCheck(PressActionCommand(
      ActionContext(X + DX, Y + DY, false, Thread, nullptr), true));
}
}  // namespace

TEST_CASE("UIBackdrop - one that carries what is drawn on it is a window, "
          "dragged by its margin; one that carries nothing stays put") {
  OverlayController& Control = Controller();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Reset();
  const int Thread = 3967;
  const std::string Overlay = "UI_Overlay_3967";
  UIBackdrop Window("T3967_window", {0.2f, 0.2f}, {0.4f, 0.4f}, Thread);
  UIBackdrop Fixed("T3967_fixed", {0.7f, 0.7f}, {0.2f, 0.2f}, Thread);
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent({0.25f, 0.25f}, {0.3f, 0.3f},
                                             "T3967_inner", "#2E2E2E",
                                             Overlay));
  RS.RenderQueue->Enqueue(OverlayAddBoxEvent({0.25f, 0.65f}, {0.1f, 0.1f},
                                             "T3967_later", "#2E2E2E",
                                             Overlay));
  // one it doesn't have is reported and left out, the rest carried
  Window.Carry({"T3967_inner", "T3967_missing"});
  RS.RenderQueue->Dispatch();
  const OverlayModel& Model = Control.GetModel();
  const UiElement* Panel = Model.Find("T3967_window_3967");
  const UiElement* Inner = Model.Find("T3967_inner");
  const UiElement* Later = Model.Find("T3967_later");
  REQUIRE(Panel != nullptr);
  REQUIRE(Inner != nullptr);
  REQUIRE(Later != nullptr);

  // on what it carries, nothing moves
  Drag(Thread, 0.4f, 0.4f, 0.1f, 0.1f);
  CHECK_EQ(Panel->Left, 0.2f);
  // on its margin, it and what it carries move as far as the cursor
  Drag(Thread, 0.22f, 0.4f, 0.1f, -0.05f);
  CHECK(Panel->Left == doctest::Approx(0.3f));
  CHECK(Panel->Top == doctest::Approx(0.15f));
  CHECK(Inner->Left == doctest::Approx(0.35f));
  CHECK(Inner->Top == doctest::Approx(0.2f));
  CHECK(Later->Left == doctest::Approx(0.25f));

  // carried later, it moves to where the window is now, and carried again
  // it isn't moved twice
  Window.Carry({"T3967_later", "T3967_inner"});
  RS.RenderQueue->Dispatch();
  CHECK(Later->Left == doctest::Approx(0.35f));
  CHECK(Later->Top == doctest::Approx(0.6f));
  CHECK(Inner->Left == doctest::Approx(0.35f));
  // placed again where its window's own code thinks it is
  RS.RenderQueue->Enqueue(OverlayEditPanelEvent(
      "T3967_inner", Overlay, {-1.f, -1.f}, {0.25f, 0.25f}));
  RS.RenderQueue->Dispatch();
  CHECK(Inner->Left == doctest::Approx(0.35f));
  CHECK(Inner->Top == doctest::Approx(0.2f));

  // a backdrop that carries nothing is no window
  Drag(Thread, 0.75f, 0.75f, -0.1f, -0.1f);
  CHECK_EQ(Model.Find("T3967_fixed_3967")->Left, 0.7f);
  // nor is something that doesn't exist
  RS.RenderQueue->Enqueue(
      OverlayWindowEvent("T3967_nothing", Overlay, {"T3967_inner"}));
  RS.RenderQueue->Dispatch();
  CHECK(Inner->Left == doctest::Approx(0.35f));
  RS.RenderQueue->Reset();
}

TEST_CASE("OverlayController - a pie is round about its centre, cut into its "
          "slices' colours, carried with its window, and names the slice "
          "under the cursor") {
  OverlayController& Control = Controller();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Reset();
  const int Thread = 3968;
  const std::string Overlay = "UI_Overlay_3968";
  const std::string Tooltip = Overlay + "_tooltip";
  UIBackdrop Window("T3968_window", {0.2f, 0.2f}, {0.5f, 0.5f}, Thread);
  RS.RenderQueue->Enqueue(
      OverlayAddPieEvent("T3968_pie", Overlay, {0.4f, 0.4f}, 0.1f));
  // with no centre, a name taken, or no overlay, there is no pie
  RS.RenderQueue->Enqueue(OverlayAddPieEvent("T3968_flat", Overlay, {0.4f},
                                             0.1f));
  RS.RenderQueue->Enqueue(
      OverlayAddPieEvent("T3968_pie", Overlay, {0.9f, 0.9f}, 0.3f));
  RS.RenderQueue->Enqueue(
      OverlayAddPieEvent("T3968_lost", "UI_Overlay_none", {0.4f, 0.4f}, 0.1f));
  RS.RenderQueue->Dispatch();
  const OverlayModel& Model = Control.GetModel();
  const UiElement* Pie = Model.Find("T3968_pie");
  REQUIRE(Pie != nullptr);
  CHECK(Model.Find("T3968_flat") == nullptr);
  CHECK(Model.Find("T3968_lost") == nullptr);
  // as wide as it is high in its viewport, which is wider than it is high,
  // about its centre
  CHECK(Pie->Height == doctest::Approx(0.2f));
  CHECK_GT(Pie->Width, 0.f);
  CHECK_LT(Pie->Width, Pie->Height);
  CHECK(Pie->Left + Pie->Width * 0.5f == doctest::Approx(0.4f));
  CHECK(Pie->Top == doctest::Approx(0.3f));
  // and nothing in it until it has slices
  CHECK(Pie->Children.empty());

  const auto VisibleColours = [&Model, Pie]() {
    std::set<std::string> Colours;
    for (const std::string& Strip : Pie->Children) {
      const UiElement* Drawn = Model.Find(Strip);
      CHECK_EQ(Drawn->Parent, "T3968_pie");
      if (Drawn->Visible) Colours.insert(Drawn->Material);
    }
    return Colours;
  };
  const auto Point = [&Control, &Model, &Tooltip](float X, float Y) {
    Control.OverlayCursorCheck(
        CursorMovementEvent({0.f, 0.f}, {X, Y}, 3968, nullptr));
    const UiElement* Shown = Model.Find(Tooltip);
    return Shown != nullptr && Shown->Visible
               ? Model.Find(Tooltip + "_text")->Caption
               : std::string();
  };

  // a colour it doesn't know is drawn in the style's first group colour
  RS.RenderQueue->Enqueue(OverlaySetPieEvent(
      "T3968_pie", Overlay,
      {{"Left", 1, "#FF0000"}, {"Right", 1, "NOT_A_COLOUR"}}));
  // there's no pie to slice
  RS.RenderQueue->Enqueue(
      OverlaySetPieEvent("T3968_none", Overlay, {{"Left", 1, "#FF0000"}}));
  RS.RenderQueue->Dispatch();
  const std::size_t Strips = Pie->Children.size();
  CHECK_GT(Strips, 0u);
  CHECK(VisibleColours() ==
        std::set<std::string>{"#FF0000", UiStyle::Game().GroupColour(0)});
  CHECK(Model.Find("T3968_none") == nullptr);
  // every strip is drawn as the model has it, and a strip whose drawing has
  // drifted is found
  for (const std::string& Strip : Pie->Children) {
    CHECK_EQ(Control.DrawnMismatch(Strip), "");
  }
  CHECK_EQ(Control.DrawnMismatch("T3968_missing"), "");
  Rml::Element* Drawn = Control.FindDrawn(Pie->Children.front());
  REQUIRE(Drawn != nullptr);
  Drawn->SetProperty(Rml::PropertyId::Left,
                     Rml::Property(-5.f, Rml::Unit::VW));
  CHECK_NE(Control.DrawnMismatch(Pie->Children.front()), "");
  Drawn->SetProperty("display", "none");
  CHECK_NE(Control.DrawnMismatch(Pie->Children.front()), "");
  // put back, as nothing else would
  const UiElement* First = Model.Find(Pie->Children.front());
  Drawn->SetProperty(Rml::PropertyId::Left,
                     Rml::Property(First->Left * 100.f, Rml::Unit::VW));
  Drawn->SetProperty("display", "block");
  CHECK_EQ(Control.DrawnMismatch(Pie->Children.front()), "");
  // the first slice clockwise from the top is the right half
  CHECK_EQ(Point(0.43f, 0.4f), "Left");
  const UiElement* Label = Model.Find(Tooltip);
  REQUIRE(Label != nullptr);
  CHECK_GT(Label->Layer, Model.Find("T3968_window_3968")->Layer);
  CHECK_GE(Label->Left, 0.43f);
  CHECK_EQ(Point(0.37f, 0.4f), "Right");
  // off it, in its corner outside the circle, and off the pie, nothing
  CHECK_EQ(Point(Pie->Left + 0.002f, 0.302f), "");
  CHECK_EQ(Point(0.6f, 0.6f), "");

  // carried, it moves with its window, its strips inside it
  Window.Carry({"T3968_pie"});
  RS.RenderQueue->Dispatch();
  Drag(Thread, 0.22f, 0.6f, 0.1f, 0.f);
  CHECK(Pie->Left + Pie->Width * 0.5f == doctest::Approx(0.5f));
  CHECK_EQ(Point(0.53f, 0.4f), "Left");
  // sliced again where it is now, in fewer colours, it stays there, its
  // spare strips hidden rather than made again
  RS.RenderQueue->Enqueue(
      OverlaySetPieEvent("T3968_pie", Overlay, {{"All", 3, "#00FF00"}}));
  RS.RenderQueue->Dispatch();
  CHECK(Pie->Left + Pie->Width * 0.5f == doctest::Approx(0.5f));
  CHECK(VisibleColours() == std::set<std::string>{"#00FF00"});
  CHECK_EQ(Pie->Children.size(), Strips);
  CHECK_EQ(Point(0.45f, 0.4f), "All");
  // with no slices it shows nothing, and names nothing
  RS.RenderQueue->Enqueue(OverlaySetPieEvent("T3968_pie", Overlay, {}));
  RS.RenderQueue->Dispatch();
  CHECK(VisibleColours().empty());
  CHECK_EQ(Point(0.5f, 0.4f), "");

  // hidden, it takes its label with it
  RS.RenderQueue->Enqueue(
      OverlaySetPieEvent("T3968_pie", Overlay, {{"All", 3, "#00FF00"}}));
  RS.RenderQueue->Dispatch();
  CHECK_EQ(Point(0.5f, 0.4f), "All");
  RS.RenderQueue->Enqueue(
      ChangeOverlayVisibilityEvent(Overlay, "T3968_pie", false));
  RS.RenderQueue->Dispatch();
  CHECK_FALSE(Model.Find(Tooltip)->Visible);
  CHECK_EQ(Point(0.5f, 0.4f), "");
  RS.RenderQueue->Reset();
}

TEST_CASE("OverlayController - the slice of a pressable pie under the cursor "
          "is darker, and pressing it calls back with the slice's id") {
  OverlayController& Control = Controller();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Reset();
  const int Thread = 3970;
  const std::string Overlay = "UI_Overlay_3970";
  EventBus Bus;
  EventQueue Queue(&Bus);
  std::vector<int32_t> Pressed;
  // makes the thread's overlay, away from the pies
  UIBackdrop Window("T3970_window", {0.85f, 0.85f}, {0.1f, 0.1f}, Thread);
  RS.RenderQueue->Enqueue(
      OverlayAddPieEvent("T3970_pie", Overlay, {0.4f, 0.4f}, 0.1f));
  RS.RenderQueue->Enqueue(
      OverlayAddPieEvent("T3970_plain", Overlay, {0.7f, 0.4f}, 0.1f));
  const std::vector<PieSlice> Slices = {{"Left", 1, "#FF0000", 7},
                                        {"Right", 1, "#0000FF", 9}};
  RS.RenderQueue->Enqueue(OverlaySetPieEvent("T3970_pie", Overlay, Slices));
  RS.RenderQueue->Enqueue(OverlaySetPieEvent("T3970_plain", Overlay, Slices));
  // a pie that isn't there can't be pressed
  RS.RenderQueue->Enqueue(OverlayPiePressEvent(
      "T3970_none", Overlay, [](EventQueue&, int32_t) {}, &Queue));
  RS.RenderQueue->Enqueue(OverlayPiePressEvent(
      "T3970_pie", Overlay,
      [&Pressed](EventQueue&, int32_t Id) { Pressed.push_back(Id); }, &Queue));
  RS.RenderQueue->Dispatch();
  const OverlayModel& Model = Control.GetModel();
  const auto Colours = [&Model](const std::string& Name) {
    std::set<std::string> Seen;
    for (const std::string& Strip : Model.Find(Name)->Children) {
      if (Model.Find(Strip)->Visible) Seen.insert(Model.Find(Strip)->Material);
    }
    return Seen;
  };
  const auto Point = [&Control](float X, float Y) {
    Control.OverlayCursorCheck(
        CursorMovementEvent({0.f, 0.f}, {X, Y}, 3970, nullptr));
  };
  const auto Press = [&Control](float X, float Y) {
    Control.OverlayPressedCheck(PressActionCommand(
        ActionContext(X, Y, true, 3970, nullptr), false));
    Control.OverlayPressedCheck(PressActionCommand(
        ActionContext(X, Y, false, 3970, nullptr), true));
  };
  CHECK(Colours("T3970_pie") == std::set<std::string>{"#FF0000", "#0000FF"});

  // the right half is the first slice: darker while the cursor is on it,
  // and back to its colour once it leaves
  Point(0.43f, 0.4f);
  CHECK(Colours("T3970_pie") == std::set<std::string>{"#B30000", "#0000FF"});
  Point(0.37f, 0.4f);
  CHECK(Colours("T3970_pie") == std::set<std::string>{"#FF0000", "#0000B3"});
  Point(0.6f, 0.6f);
  CHECK(Colours("T3970_pie") == std::set<std::string>{"#FF0000", "#0000FF"});

  // one nothing presses stays as it is under the cursor
  Point(0.73f, 0.4f);
  CHECK(Colours("T3970_plain") ==
        std::set<std::string>{"#FF0000", "#0000FF"});
  Press(0.73f, 0.4f);
  Press(0.9f, 0.9f);
  CHECK(Pressed.empty());

  Press(0.43f, 0.4f);
  Press(0.37f, 0.4f);
  CHECK(Pressed == std::vector<int32_t>{7, 9});
  RS.RenderQueue->Reset();
}
