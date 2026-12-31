// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <string>
#include <vector>

#include "engine/core/ConfigManager.h"
#include "engine/core/ErrorReporter.h"
#include "engine/render/RenderColours.h"
#include "engine/ui/UiStyle.h"

namespace {
// a player's UiStyle, as a custom file the test writes and takes away again
class CustomStyle {
 public:
  CustomStyle(const std::string& Instance, const std::string& Json)
      : Path(std::filesystem::current_path() / "config" / "custom" /
             ("UiStyle" + Instance + ".json")) {
    std::filesystem::create_directories(Path.parent_path());
    std::ofstream(Path) << Json;
  }
  ~CustomStyle() {
    std::error_code Ignored;
    std::filesystem::remove(Path, Ignored);
  }

 private:
  std::filesystem::path Path;
};
}  // namespace

TEST_CASE("UiStyle - the default file gives the built-in style") {
  ErrorReporter Reporter;
  ConfigManager Config("UiStyle", &Reporter, "_style_test_1");
  const UiStyle Style = UiStyle::Load(&Config, &Reporter);
  const UiStyle BuiltIn;
  CHECK(Style.TextHeight == BuiltIn.TextHeight);
  CHECK_EQ(Style.TextColour, BuiltIn.TextColour);
  CHECK_EQ(Style.ButtonColour, BuiltIn.ButtonColour);
  CHECK_EQ(Style.HoverColour, BuiltIn.HoverColour);
  CHECK_EQ(Style.PressedColour, BuiltIn.PressedColour);
  CHECK(Style.ButtonPaddingX == BuiltIn.ButtonPaddingX);
  CHECK(Style.ButtonPaddingY == BuiltIn.ButtonPaddingY);
  CHECK_EQ(Style.BorderColour, BuiltIn.BorderColour);
  CHECK(Style.BorderWidth == BuiltIn.BorderWidth);
  CHECK_EQ(Style.ProgressBackdropColour, BuiltIn.ProgressBackdropColour);
  CHECK_EQ(Style.ProgressFillColour, BuiltIn.ProgressFillColour);
  CHECK(Style.GroupColours == BuiltIn.GroupColours);
  CHECK(Style.ChartColours == BuiltIn.ChartColours);
}

TEST_CASE("UiStyle - a chart's slices take its colours in turn, starting "
          "again past the last, each a colour of its own") {
  const UiStyle Style;
  REQUIRE_GE(Style.ChartColours.size(), 2u);
  for (std::size_t i = 0; i < Style.ChartColours.size(); ++i) {
    CHECK(RenderColours::FlatColour(Style.ChartColour(i), nullptr));
    CHECK_NE(Style.ChartColour(i), Style.ChartColour(i + 1));
  }
  CHECK_EQ(Style.ChartColour(Style.ChartColours.size()),
           Style.ChartColours[0]);
}

TEST_CASE("UiStyle - a group darkens with each level out, behind its "
          "buttons, and a level past the list takes its last colour") {
  const UiStyle Style;
  REQUIRE_EQ(Style.GroupColours.size(), 3);
  Rgba Button, Border;
  REQUIRE(RenderColours::FlatColour(Style.ButtonColour, &Button));
  REQUIRE(RenderColours::FlatColour(Style.BorderColour, &Border));
  float Above = Button.R;
  for (int Depth = 0; Depth < 3; ++Depth) {
    CAPTURE(Depth);
    CHECK_EQ(Style.GroupColour(Depth), Style.GroupColours[Depth]);
    Rgba Group;
    REQUIRE(RenderColours::FlatColour(Style.GroupColour(Depth), &Group));
    CHECK(Group.R == Group.G);
    CHECK(Group.G == Group.B);
    CHECK_LT(Group.R, Above);
    CHECK_GT(Group.R, Border.R);
    Above = Group.R;
  }
  CHECK_EQ(Style.GroupColour(3), Style.GroupColours[2]);
  CHECK_EQ(Style.GroupColour(100), Style.GroupColours[2]);
  CHECK_EQ(Style.GroupColour(-1), Style.GroupColours[0]);
}

TEST_CASE("UiStyle - a button darkens as it is hovered then pressed, but "
          "never past its border") {
  const UiStyle Style;
  Rgba Button, Hover, Pressed, Border;
  REQUIRE(RenderColours::FlatColour(Style.ButtonColour, &Button));
  REQUIRE(RenderColours::FlatColour(Style.HoverColour, &Hover));
  REQUIRE(RenderColours::FlatColour(Style.PressedColour, &Pressed));
  REQUIRE(RenderColours::FlatColour(Style.BorderColour, &Border));
  for (const Rgba* Grey : {&Button, &Hover, &Pressed, &Border}) {
    CHECK(Grey->R == Grey->G);
    CHECK(Grey->G == Grey->B);
  }
  CHECK_GT(Button.R, Hover.R);
  CHECK_GT(Hover.R, Pressed.R);
  CHECK_GE(Pressed.R, Border.R);
}

TEST_CASE("UiStyle - a progress bar is a backdrop darker than a button, "
          "filled lighter than one, inside a button's border") {
  const UiStyle Style;
  Rgba Button, Backdrop, Fill, Border;
  REQUIRE(RenderColours::FlatColour(Style.ButtonColour, &Button));
  REQUIRE(RenderColours::FlatColour(Style.ProgressBackdropColour, &Backdrop));
  REQUIRE(RenderColours::FlatColour(Style.ProgressFillColour, &Fill));
  REQUIRE(RenderColours::FlatColour(Style.BorderColour, &Border));
  for (const Rgba* Grey : {&Backdrop, &Fill}) {
    CHECK(Grey->R == Grey->G);
    CHECK(Grey->G == Grey->B);
  }
  CHECK_LT(Backdrop.R, Button.R);
  CHECK_GT(Backdrop.R, Border.R);
  CHECK_GT(Fill.R, Button.R);
  // set behind its group, the backdrop still stands out from it
  Rgba Group;
  REQUIRE(RenderColours::FlatColour(Style.GroupColour(0), &Group));
  CHECK_NE(Backdrop.R, Group.R);
}

TEST_CASE("UiStyle - a player's file overrides the default, names or hex") {
  CustomStyle File("_style_test_2", R"({
    "TextHeight": 0.04, "TextColour": "#10203040", "ButtonColour": "GREEN",
    "ButtonPaddingX": 0.0, "ButtonPaddingY": 0.5, "BorderColour": "BLACK",
    "BorderWidth": 0.0, "GroupColours": ["BLUE"], "ChartColours": ["RED"],
    "ProgressBackdropColour": "BLACK", "ProgressFillColour": "#00FF00" })");
  ErrorReporter Reporter;
  ConfigManager Config("UiStyle", &Reporter, "_style_test_2");
  const UiStyle Style = UiStyle::Load(&Config, &Reporter);
  CHECK(Style.TextHeight == 0.04f);
  CHECK_EQ(Style.TextColour, "#10203040");
  CHECK_EQ(Style.ButtonColour, "GREEN");
  // the ends of a range are in it
  CHECK(Style.ButtonPaddingX == 0.f);
  CHECK(Style.ButtonPaddingY == 0.5f);
  CHECK_EQ(Style.BorderColour, "BLACK");
  CHECK(Style.BorderWidth == 0.f);
  CHECK_EQ(Style.ProgressBackdropColour, "BLACK");
  CHECK_EQ(Style.ProgressFillColour, "#00FF00");
  // a list of one colour is every level's
  CHECK(Style.GroupColours == std::vector<std::string>{"BLUE"});
  CHECK_EQ(Style.GroupColour(0), "BLUE");
  CHECK_EQ(Style.GroupColour(5), "BLUE");
  CHECK_EQ(Style.ChartColour(3), "RED");
  // keys the player's file leaves out come from the default
  CHECK_EQ(Style.HoverColour, UiStyle().HoverColour);
}

TEST_CASE("UiStyle - a value that can't be used keeps the built-in one") {
  CustomStyle File("_style_test_3", R"({
    "TextHeight": 0.0, "ButtonPaddingX": -0.01, "ButtonPaddingY": 0.51,
    "TextColour": "#GG0000", "ButtonColour": "CRIMSON",
    "HoverColour": "#12345", "PressedColour": 7, "BorderColour": "",
    "BorderWidth": 0.6, "ProgressBackdropColour": "#1234567",
    "ProgressFillColour": "SILVER" })");
  ErrorReporter Reporter;
  ConfigManager Config("UiStyle", &Reporter, "_style_test_3");
  const UiStyle Style = UiStyle::Load(&Config, &Reporter);
  const UiStyle BuiltIn;
  CHECK(Style.TextHeight == BuiltIn.TextHeight);
  CHECK(Style.ButtonPaddingX == BuiltIn.ButtonPaddingX);
  CHECK(Style.ButtonPaddingY == BuiltIn.ButtonPaddingY);
  CHECK_EQ(Style.TextColour, BuiltIn.TextColour);
  CHECK_EQ(Style.ButtonColour, BuiltIn.ButtonColour);
  CHECK_EQ(Style.HoverColour, BuiltIn.HoverColour);
  CHECK_EQ(Style.BorderColour, BuiltIn.BorderColour);
  CHECK(Style.BorderWidth == BuiltIn.BorderWidth);
  CHECK_EQ(Style.ProgressBackdropColour, BuiltIn.ProgressBackdropColour);
  CHECK_EQ(Style.ProgressFillColour, BuiltIn.ProgressFillColour);
  // not a string: ConfigManager falls back to the default file's
  CHECK_EQ(Style.PressedColour, BuiltIn.PressedColour);
}

TEST_CASE("UiStyle - group colours are taken whole or not at all") {
  const UiStyle BuiltIn;
  // empty, one bad colour among good ones, not strings, and not a list
  for (const char* Json :
       {R"({ "GroupColours": [] })",
        R"({ "GroupColours": ["#111111", "#12345", "#333333"] })",
        R"({ "GroupColours": [1, 2] })", R"({ "GroupColours": "#111111" })"}) {
    CAPTURE(Json);
    CustomStyle File("_style_test_4", Json);
    ErrorReporter Reporter;
    ConfigManager Config("UiStyle", &Reporter, "_style_test_4");
    const UiStyle Style = UiStyle::Load(&Config, &Reporter);
    CHECK(Style.GroupColours == BuiltIn.GroupColours);
  }
}

TEST_CASE("RenderColours - hex colours, with and without alpha, any case") {
  Rgba Colour;
  REQUIRE(RenderColours::FlatColour("#FF8000", &Colour));
  CHECK(Colour == Rgba{1.f, 128.f / 255.f, 0.f, 1.f});
  REQUIRE(RenderColours::FlatColour("#00ff0080", &Colour));
  CHECK(Colour == Rgba{0.f, 1.f, 0.f, 128.f / 255.f});

  // the wrong length, no hash, or a digit that isn't hex. Out is untouched
  const Rgba Before = Colour;
  for (const char* Bad : {"#FFF", "#FF00000", "FF0000", "#FF00ZZ", "#", ""}) {
    CAPTURE(Bad);
    CHECK_FALSE(RenderColours::FlatColour(Bad, &Colour));
    CHECK(Colour == Before);
  }
  CHECK(RenderColours::FlatColour("#000000", nullptr));
}
