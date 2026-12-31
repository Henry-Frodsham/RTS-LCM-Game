// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <RmlUi/Core.h>

#include <string>
#include <vector>

#include "engine/core/EventQueue.h"
#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayController.h"
#include "engine/ui/UIGroupedBoundBox.h"
#include "engine/ui/UINumberEntry.h"
#include "engine/ui/UITextEntry.h"
#include "engine/ui/UiStyle.h"
#include "engine/core/Utf8Text.h"
#include "engine/input/InputCommand.h"
#include "engine/ui/OverlayName.h"

// a text entry is a box a press focuses, showing a blinking caret after its
// text. typing goes into the focused one, which grows to fit, and shrinks
// back to its width, text cut off, when a press elsewhere unfocuses it

namespace {
OverlayController& Controller() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  return *RS.GetOverlayController();
}

std::string OverlayOf(int Thread) {
  return PlayerOverlayName(Thread);
}

// an entry made straight on the controller, recording what it reports
struct Entry {
  OverlayController& Control = Controller();
  int Thread;
  std::string Box;
  EventQueue Queue;
  std::vector<std::string> Changes;

  explicit Entry(int ThreadId, const std::string& Initial = "",
                 size_t Longest = 64)
      : Thread(ThreadId), Box("T_entry_" + std::to_string(ThreadId)) {
    Control.CreateOverlay(CreateOverlayEvent(OverlayOf(Thread)));
    Control.AddTextEntry(OverlayAddTextEntryEvent(
        Box, Box + "_text", Box + "_caret", OverlayOf(Thread), {0.2f, 0.3f},
        0.1f, Initial, Longest,
        [this](EventQueue&, const std::string& Text) {
          Changes.push_back(Text);
        },
        &Queue));
  }
  // the controller outlives the test, so what it focused mustn't stay so
  ~Entry() { Unfocus(); }

  const UiElement& Element(const std::string& Suffix = "") const {
    const UiElement* Found = Control.GetModel().Find(Box + Suffix);
    REQUIRE(Found != nullptr);
    return *Found;
  }
  const std::string& Text() const { return Element("_text").Caption; }
  bool CaretShown() const { return Element("_caret").Visible; }

  void Press(float X, float Y, bool Released = false, int By = 0) {
    Control.OverlayPressedCheck(PressActionCommand(
        ActionContext(X, Y, !Released, By == 0 ? Thread : By, nullptr),
        Released));
  }
  void Focus() { Press(0.22f, 0.31f); }
  void Unfocus() { Press(0.9f, 0.9f); }
  void Type(const std::string& Typed, TextEdit Edit = TextEdit::Insert) {
    Control.TypeText(TypedTextCommand(Thread, Edit, Typed));
  }
};
}  // namespace

TEST_CASE("UITextEntry - it starts unfocused, its width, a line of text "
          "tall, bordered, with no caret") {
  Entry E(950, "name");
  const UiElement& Box = E.Element();
  CHECK(Box.Left == doctest::Approx(0.2f));
  CHECK(Box.Top == doctest::Approx(0.3f));
  CHECK(Box.Width == doctest::Approx(0.1f));
  const UiStyle& Style = UiStyle::Game();
  CHECK(Box.Height ==
        doctest::Approx(Style.TextHeight + 2.f * Style.ButtonPaddingY));
  CHECK(Box.Bordered);
  CHECK_EQ(Box.Material, Style.TextEntryColour);
  CHECK_EQ(E.Text(), "name");
  CHECK(E.Element("_text").Clipped);
  CHECK_FALSE(E.CaretShown());
  CHECK_FALSE(E.Control.IsTyping());
}

TEST_CASE("UITextEntry - a press on it focuses it and one anywhere else "
          "unfocuses it, only its own player's, and not a release") {
  Entry E(951);
  E.Focus();
  CHECK(E.CaretShown());
  CHECK(E.Control.IsTyping());

  // letting go, wherever, changes nothing
  E.Press(0.9f, 0.9f, true);
  CHECK(E.CaretShown());
  // another player pressing elsewhere doesn't take this one's focus
  E.Press(0.9f, 0.9f, false, 952);
  CHECK(E.CaretShown());

  E.Unfocus();
  CHECK_FALSE(E.CaretShown());
  CHECK_FALSE(E.Control.IsTyping());
  // another player can't focus it
  E.Press(0.22f, 0.31f, false, 952);
  CHECK_FALSE(E.CaretShown());
}

TEST_CASE("UITextEntry - typing grows it to fit, the caret after the text, "
          "and it shrinks back to its width unfocused") {
  Entry E(953);
  // nothing is typed into it before it is focused
  E.Type("ignored");
  CHECK_EQ(E.Text(), "");
  CHECK(E.Changes.empty());

  E.Focus();
  const float Empty = E.Element().Width;
  CHECK(Empty == doctest::Approx(0.1f));
  E.Type("short");
  CHECK_EQ(E.Text(), "short");
  E.Type(" and then a good deal longer than the box");
  CHECK_GT(E.Element().Width, 0.1f);
  // the caret sits just past the text, inside the grown box
  const UiElement& Caret = E.Element("_caret");
  const UiElement& Box = E.Element();
  CHECK_GT(Caret.Left, Box.Left + 0.1f);
  CHECK_LE(Caret.Left + Caret.Width, Box.Left + Box.Width + 1e-5f);

  E.Type("", TextEdit::Erase);
  CHECK_EQ(E.Text(), "short and then a good deal longer than the bo");
  CHECK(E.Changes ==
        std::vector<std::string>{
            "short", "short and then a good deal longer than the box",
            "short and then a good deal longer than the bo"});

  // unfocused, it is its width again with its text kept, cut off at it
  E.Unfocus();
  CHECK(E.Element().Width == doctest::Approx(0.1f));
  CHECK_EQ(E.Text(), "short and then a good deal longer than the bo");
  CHECK(E.Element("_text").Width < 0.1f);
}

TEST_CASE("UITextEntry - enter finishes, and erasing nothing changes "
          "nothing") {
  Entry E(954);
  E.Focus();
  E.Type("", TextEdit::Erase);
  CHECK(E.Changes.empty());
  E.Type("ok");
  E.Type("", TextEdit::Submit);
  CHECK_FALSE(E.CaretShown());
  CHECK_FALSE(E.Control.IsTyping());
  CHECK(E.Element().Width == doctest::Approx(0.1f));
  CHECK(E.Changes == std::vector<std::string>{"ok"});
}

TEST_CASE("UITextEntry - the caret blinks while focused, and shows again as "
          "soon as it moves") {
  Entry E(955);
  E.Focus();
  CHECK(E.CaretShown());
  E.Control.AdvanceCaret(0.3f);
  CHECK(E.CaretShown());
  E.Control.AdvanceCaret(0.3f);
  CHECK_FALSE(E.CaretShown());
  E.Control.AdvanceCaret(0.4f);
  CHECK_FALSE(E.CaretShown());
  E.Control.AdvanceCaret(0.2f);
  CHECK(E.CaretShown());
  E.Control.AdvanceCaret(0.5f);
  CHECK_FALSE(E.CaretShown());
  E.Type("a");
  CHECK(E.CaretShown());

  // unfocused, time passing never shows it
  E.Unfocus();
  for (int Step = 0; Step < 10; ++Step) {
    E.Control.AdvanceCaret(0.25f);
    CHECK_FALSE(E.CaretShown());
  }
}

TEST_CASE("UITextEntry - text is whole characters, up to its longest") {
  Entry E(956, "abcdef", 4);
  CHECK_EQ(E.Text(), "abcd");
  E.Focus();
  E.Type("e");
  CHECK_EQ(E.Text(), "abcd");
  CHECK(E.Changes.empty());

  // two bytes, one character: erased whole, and counted once
  E.Type("", TextEdit::Erase);
  E.Type("\xC3\xA9\xC3\xA9");
  CHECK_EQ(E.Text(), "abc\xC3\xA9");
  E.Type("", TextEdit::Erase);
  CHECK_EQ(E.Text(), "abc");

  CHECK_EQ(Utf8Length("a\xC3\xA9\xE2\x82\xAC"), 3);
  std::string Euro = "\xE2\x82\xAC";
  Utf8EraseLast(&Euro);
  CHECK(Euro.empty());
  Utf8EraseLast(&Euro);
  CHECK(Euro.empty());
}

TEST_CASE("UITextEntry - hidden, it loses its focus and can't be pressed") {
  Entry E(957);
  E.Focus();
  E.Control.ChangeOverlayVisibility(
      ChangeOverlayVisibilityEvent(OverlayOf(957), E.Box, false));
  CHECK_FALSE(E.CaretShown());
  CHECK_FALSE(E.Control.IsTyping());
  E.Focus();
  CHECK_FALSE(E.CaretShown());
  E.Control.ChangeOverlayVisibility(
      ChangeOverlayVisibilityEvent(OverlayOf(957), E.Box, true));
  E.Focus();
  CHECK(E.CaretShown());
}

TEST_CASE("UITextEntry - a caption longer than the box is cut off by RmlUi") {
  Entry E(958, "a caption much longer than the tenth of a viewport it has");
  Rml::Element* Drawn = E.Control.FindDrawn(E.Box + "_text");
  REQUIRE(Drawn != nullptr);
  Drawn->GetContext()->Update();
  CHECK(Drawn->GetComputedValues().overflow_x() ==
        Rml::Style::Overflow::Hidden);
  REQUIRE_GT(Drawn->GetNumChildren(), 0);
  Rml::Rectanglei Clip;
  REQUIRE(Rml::ElementUtilities::GetClippingRegion(Drawn->GetChild(0), Clip));
  const float Inside = Drawn->GetBox().GetSize(Rml::BoxArea::Padding).x;
  CHECK_LE(static_cast<float>(Clip.Width()), Inside + 1.f);
}

TEST_CASE("UITextEntry - built on the game thread, it reports what is typed "
          "and its group grows round it") {
  OverlayController& Control = Controller();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Reset();
  const int Thread = 959;
  EventQueue Queue;
  std::vector<std::string> Seen;
  UITextEntry Name("T959_name", {0.3f, 0.3f}, 0.1f, nullptr,
                   [&](EventQueue&, const std::string& Text) {
                     Seen.push_back(Text);
                   },
                   &Queue, Thread, "player", 29);
  UIGroupedBoundBox Group("T959_group", {&Name}, Thread);
  CHECK(Name.BoundedNames() == std::vector<std::string>{"T959_name_959"});
  CHECK_EQ(Name.GetText(), "player");
  RS.RenderQueue->Dispatch();

  const UiElement* GroupBox = Control.GetModel().Find("T959_group_959");
  REQUIRE(GroupBox != nullptr);
  const float Unfocused = GroupBox->Width;
  Control.OverlayPressedCheck(PressActionCommand(
      ActionContext(0.31f, 0.31f, true, Thread, nullptr), false));
  Control.TypeText(TypedTextCommand(Thread, TextEdit::Insert,
                                    " one is the best of all of us"));
  CHECK_EQ(Name.GetText(), "player one is the best of all");
  CHECK(Seen == std::vector<std::string>{"player one is the best of all"});
  CHECK_GT(GroupBox->Width, Unfocused);

  // set, as typed, but not reported, and cut to its longest
  Name.SetText("a name far too long for the entry box");
  CHECK_EQ(Name.GetText(), "a name far too long for the e");
  RS.RenderQueue->Dispatch();
  CHECK_EQ(Control.GetModel().Find("T959_name_text_959")->Caption,
           "a name far too long for the e");
  CHECK_EQ(Seen.size(), 1);

  Name.ChangeVisibility(false);
  RS.RenderQueue->Dispatch();
  CHECK_FALSE(Control.IsTyping());
  CHECK_FALSE(Control.GetModel().Find("T959_name_959")->Visible);
  RS.RenderQueue->Reset();
}

TEST_CASE("UITextEntry - a digits only entry drops whatever else is typed, "
          "or given it to start with") {
  OverlayController& Control = Controller();
  EventQueue Queue;
  std::vector<std::string> Seen;
  Control.CreateOverlay(CreateOverlayEvent(OverlayOf(961)));
  Control.AddTextEntry(OverlayAddTextEntryEvent(
      "T961_seed", "T961_seed_text", "T961_seed_caret", OverlayOf(961),
      {0.2f, 0.3f}, 0.1f, "1a2", 4,
      [&Seen](EventQueue&, const std::string& Text) { Seen.push_back(Text); },
      &Queue, true));
  const UiElement* Text = Control.GetModel().Find("T961_seed_text");
  REQUIRE(Text != nullptr);
  CHECK_EQ(Text->Caption, "12");

  Control.OverlayPressedCheck(PressActionCommand(
      ActionContext(0.22f, 0.31f, true, 961, nullptr), false));
  Control.TypeText(TypedTextCommand(961, TextEdit::Insert, "x3-\xC3\xA9 45"));
  CHECK_EQ(Text->Caption, "1234");
  // nothing a digit: no change, nothing reported
  Control.TypeText(TypedTextCommand(961, TextEdit::Insert, "abc"));
  CHECK(Seen == std::vector<std::string>{"1234"});
  Control.OverlayPressedCheck(PressActionCommand(
      ActionContext(0.9f, 0.9f, true, 961, nullptr), false));

  CHECK_EQ(DigitsIn("a1 2.3\xE2\x82\xAC"), "123");
  CHECK(DigitsIn("").empty());
}

TEST_CASE("UINumberEntry - it holds a number typed in digits, empty is 0, "
          "and too large a number is the largest it takes") {
  OverlayController& Control = Controller();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Reset();
  const int Thread = 962;
  EventQueue Queue;
  UINumberEntry Seed("T962_seed", "World Seed", {0.3f, 0.3f}, 0.1f, nullptr,
                     &Queue, Thread, 42);
  CHECK_EQ(Seed.GetNumber(), 42u);
  RS.RenderQueue->Dispatch();
  const UiElement* Label = Control.GetModel().Find("T962_seed_label_962");
  REQUIRE(Label != nullptr);
  CHECK_EQ(Label->Caption, "World Seed");
  CHECK_EQ(Label->Parent, "T962_seed_962");

  Control.OverlayPressedCheck(PressActionCommand(
      ActionContext(0.31f, 0.31f, true, Thread, nullptr), false));
  Control.TypeText(TypedTextCommand(Thread, TextEdit::Insert, "7z"));
  CHECK_EQ(Seed.GetNumber(), 427u);
  for (int Erase = 0; Erase < 3; ++Erase) {
    Control.TypeText(TypedTextCommand(Thread, TextEdit::Erase, ""));
  }
  CHECK_EQ(Seed.GetText(), "");
  CHECK_EQ(Seed.GetNumber(), 0u);
  Control.TypeText(TypedTextCommand(Thread, TextEdit::Insert, "12345678901"));
  CHECK_EQ(Seed.GetNumber(), 123456789u);
  Control.OverlayPressedCheck(PressActionCommand(
      ActionContext(0.9f, 0.9f, true, Thread, nullptr), false));

  Seed.SetNumber(4000000000u);
  CHECK_EQ(Seed.GetNumber(), UINumberEntry::kLargest);
  Seed.SetNumber(0);
  CHECK_EQ(Seed.GetText(), "0");
  UINumberEntry Huge("T962_huge", "", {0.3f, 0.5f}, 0.1f, nullptr, &Queue,
                     Thread, 4000000000u);
  CHECK_EQ(Huge.GetNumber(), UINumberEntry::kLargest);
  RS.RenderQueue->Reset();
}

TEST_CASE("UITextEntry - one in a window opened over the rest is focused by "
          "a press on it, and not by one on the window beside it") {
  Entry E(960);
  const std::string Backdrop = "T_backdrop_960";
  E.Control.AddBox(OverlayAddBoxEvent({0.1f, 0.2f}, {0.5f, 0.5f}, Backdrop,
                                      UiStyle::Game().PopupColour,
                                      OverlayOf(960), true, -100));
  E.Control.AddWindow(
      OverlayWindowEvent(Backdrop, OverlayOf(960), {E.Box}, 1));
  E.Focus();
  CHECK(E.CaretShown());
  E.Unfocus();
  // a press on the backdrop, off the entry, leaves it unfocused
  E.Press(0.4f, 0.6f);
  CHECK_FALSE(E.CaretShown());
}
