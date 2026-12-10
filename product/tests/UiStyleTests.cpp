// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <string>

#include "core/ConfigManager.h"
#include "core/ErrorReporter.h"
#include "render/RenderColours.h"
#include "ui/UiStyle.h"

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

  // and the colours it starts with are the ones the UI always had
  Rgba Red;
  Rgba Hex;
  REQUIRE(RenderColours::FlatColour("RED", &Red));
  REQUIRE(RenderColours::FlatColour(Style.ButtonColour, &Hex));
  CHECK(Hex == Red);
}

TEST_CASE("UiStyle - a player's file overrides the default, names or hex") {
  CustomStyle File("_style_test_2", R"({
    "TextHeight": 0.04, "TextColour": "#10203040", "ButtonColour": "GREEN",
    "ButtonPaddingX": 0.0, "ButtonPaddingY": 0.5 })");
  ErrorReporter Reporter;
  ConfigManager Config("UiStyle", &Reporter, "_style_test_2");
  const UiStyle Style = UiStyle::Load(&Config, &Reporter);
  CHECK(Style.TextHeight == 0.04f);
  CHECK_EQ(Style.TextColour, "#10203040");
  CHECK_EQ(Style.ButtonColour, "GREEN");
  // the ends of a range are in it
  CHECK(Style.ButtonPaddingX == 0.f);
  CHECK(Style.ButtonPaddingY == 0.5f);
  // keys the player's file leaves out come from the default
  CHECK_EQ(Style.HoverColour, UiStyle().HoverColour);
}

TEST_CASE("UiStyle - a value that can't be used keeps the built-in one") {
  CustomStyle File("_style_test_3", R"({
    "TextHeight": 0.0, "ButtonPaddingX": -0.01, "ButtonPaddingY": 0.51,
    "TextColour": "#GG0000", "ButtonColour": "CRIMSON",
    "HoverColour": "#12345", "PressedColour": 7 })");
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
  // not a string: ConfigManager falls back to the default file's
  CHECK_EQ(Style.PressedColour, BuiltIn.PressedColour);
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
