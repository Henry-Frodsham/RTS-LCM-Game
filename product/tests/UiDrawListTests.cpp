// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <string>
#include <vector>

#include "OverlayModel.h"
#include "UiDrawList.h"
#include "UiFont.h"
#include "ViewPortController.h"

// what the overlay model draws over a viewport, built without a GPU. the
// order and the visibility rules are Ogre's, which the menus were laid out
// against: a panel covering another one has to stay on top of it

namespace {
UiElement Panel(const std::string& Name, const std::string& Overlay,
                const std::string& Parent = "",
                const std::string& Material = "RED") {
  UiElement Element;
  Element.Name = Name;
  Element.Overlay = Overlay;
  Element.Parent = Parent;
  Element.Left = 0.1f;
  Element.Top = 0.2f;
  Element.Width = 0.3f;
  Element.Height = 0.4f;
  Element.Material = Material;
  return Element;
}

UiElement Text(const std::string& Name, const std::string& Overlay,
               const std::string& Parent, const std::string& Caption) {
  UiElement Element = Panel(Name, Overlay, Parent, "");
  Element.Kind = UiElementKind::Text;
  Element.Caption = Caption;
  return Element;
}

const UiFont& Font() {
  static UiFont Loaded;
  static const bool Ok = Loaded.Load(UiFont::DefaultPath(), nullptr);
  REQUIRE(Ok);
  return Loaded;
}
}  // namespace

TEST_CASE("UiDrawList - a panel is drawn before its children, the children "
          "in name order, and a later overlay's elements interleave") {
  OverlayModel Model;
  Model.AddOverlay("A", nullptr);
  Model.AddOverlay("B", nullptr);
  Model.FindOverlay("A")->Visible = true;
  Model.FindOverlay("B")->Visible = true;
  // added out of name order: Ogre kept children sorted by name
  Model.AddElement(Panel("A_Root", "A"));
  Model.AddElement(Panel("A_Zed", "A", "A_Root"));
  Model.AddElement(Panel("A_Alpha", "A", "A_Root"));
  Model.AddElement(Panel("B_Root", "B"));

  const UiDrawList List = BuildUiDrawList(Model, nullptr, Font(), 1.f);
  // numbered 10000, 10001, 10002 in A and 10000 in B: the two roots share a
  // number, and A's name sorts first
  CHECK(List.Drawn ==
        std::vector<std::string>{"A_Root", "B_Root", "A_Alpha", "A_Zed"});
  CHECK(List.Colour.size() == 4 * 6);
  REQUIRE(List.Batches.size() == 1);
  CHECK(List.Batches[0].Kind == UiBatchKind::Colour);
  CHECK(List.Batches[0].Count == 4 * 6);
}

TEST_CASE("UiDrawList - an overlay of a viewport is drawn over that viewport "
          "only, and one of none over every viewport while it is visible") {
  ViewPortController Mine(800, 600);
  ViewPortController Theirs(800, 600);
  OverlayModel Model;
  Model.AddOverlay("Mine", &Mine);
  Model.AddOverlay("Shared", nullptr);
  Model.AddElement(Panel("Mine_Box", "Mine"));
  Model.AddElement(Panel("Shared_Box", "Shared"));

  // a viewport's overlay shows whatever its Visible says; the shared one
  // waits to be shown
  CHECK(BuildUiDrawList(Model, &Mine, Font(), 1.f).Drawn ==
        std::vector<std::string>{"Mine_Box"});
  CHECK(BuildUiDrawList(Model, &Theirs, Font(), 1.f).Drawn.empty());

  Model.FindOverlay("Shared")->Visible = true;
  CHECK(BuildUiDrawList(Model, &Theirs, Font(), 1.f).Drawn ==
        std::vector<std::string>{"Shared_Box"});
  CHECK(IsOverlayDrawnOver(*Model.FindOverlay("Shared"), &Mine));
  CHECK_FALSE(IsOverlayDrawnOver(*Model.FindOverlay("Mine"), nullptr));
}

TEST_CASE("UiDrawList - hidden, transparent and colourless panels draw "
          "nothing, and a hidden panel hides its children") {
  OverlayModel Model;
  Model.AddOverlay("A", nullptr);
  Model.FindOverlay("A")->Visible = true;
  Model.AddElement(Panel("Hidden", "A"));
  Model.AddElement(Panel("Hidden_Child", "A", "Hidden"));
  Model.AddElement(Panel("Clear", "A"));
  Model.AddElement(Panel("Clear_Child", "A", "Clear"));
  Model.AddElement(Panel("Unit", "A", "", "WHITE"));
  Model.Find("Hidden")->Visible = false;
  Model.Find("Clear")->Transparent = true;

  // a transparent panel's children still show; only it is see-through
  CHECK(BuildUiDrawList(Model, nullptr, Font(), 1.f).Drawn ==
        std::vector<std::string>{"Clear_Child"});
}

TEST_CASE("UiDrawList - text is a white quad per glyph, as tall as the "
          "character height, spaces leaving a gap") {
  OverlayModel Model;
  Model.AddOverlay("A", nullptr);
  Model.FindOverlay("A")->Visible = true;
  Model.AddElement(Panel("Box", "A"));
  Model.Find("Box")->Transparent = true;
  Model.AddElement(Text("Label", "A", "Box", "A B"));

  const float Aspect = 2.f;
  const UiDrawList List = BuildUiDrawList(Model, nullptr, Font(), Aspect);
  CHECK(List.Drawn == std::vector<std::string>{"Label"});
  REQUIRE(List.Text.size() == 2 * 6);
  REQUIRE(List.Batches.size() == 1);
  CHECK(List.Batches[0].Kind == UiBatchKind::Text);

  // from the label's corner, which is placed from its parent's
  const UiBox Box = Model.DerivedBox("Label");
  const float CharHeight = Model.Find("Label")->CharHeight;
  const UiTextVertex& A = List.Text[0];
  CHECK(A.X == doctest::Approx(Box.Left));
  CHECK(A.Y == doctest::Approx(Box.Top));
  CHECK(A.Abgr == PackAbgr(1.f, 1.f, 1.f, 1.f));
  CHECK(List.Text[2].Y == doctest::Approx(Box.Top + CharHeight));

  // the second glyph starts past the A and the space
  const float Advance = (Font().Advance('A') + Font().Advance(' ')) *
                        CharHeight / Aspect;
  CHECK(List.Text[6].X == doctest::Approx(Box.Left + Advance));
}

TEST_CASE("UiFont - the glyph atlas holds every printable character, each "
          "with ink inside its own cell") {
  const UiFont& Loaded = Font();
  REQUIRE(Loaded.AtlasWidth() == 512);
  REQUIRE(Loaded.AtlasHeight() > 0);
  // a power of two tall, which every backend can sample
  CHECK_EQ((Loaded.AtlasHeight() & (Loaded.AtlasHeight() - 1)), 0);
  CHECK(Loaded.AtlasPixels().size() ==
        static_cast<size_t>(Loaded.AtlasWidth()) * Loaded.AtlasHeight());

  for (int Code = 33; Code <= 126; ++Code) {
    CAPTURE(Code);
    UiGlyph Glyph;
    REQUIRE(Loaded.Glyph(static_cast<unsigned char>(Code), &Glyph));
    CHECK(Glyph.U0 < Glyph.U1);
    CHECK(Glyph.V0 < Glyph.V1);
    CHECK(Glyph.U1 <= 1.f);
    CHECK(Glyph.V1 <= 1.f);

    // something is drawn inside the cell
    const int X0 = static_cast<int>(Glyph.U0 * Loaded.AtlasWidth());
    const int X1 = static_cast<int>(Glyph.U1 * Loaded.AtlasWidth());
    const int Y0 = static_cast<int>(Glyph.V0 * Loaded.AtlasHeight());
    const int Y1 = static_cast<int>(Glyph.V1 * Loaded.AtlasHeight());
    int Ink = 0;
    for (int Y = Y0; Y < Y1; ++Y) {
      for (int X = X0; X < X1; ++X) {
        Ink += Loaded.AtlasPixels()[Y * Loaded.AtlasWidth() + X];
      }
    }
    CHECK_GT(Ink, 0);
  }

  // a space has nothing to draw, nor has anything past ASCII
  CHECK_FALSE(Loaded.Glyph(' ', nullptr));
  CHECK_FALSE(Loaded.Glyph(0xE9, nullptr));
}

TEST_CASE("UiFont - a missing file, an empty one or one that isn't a font "
         "fails, says which file, and leaves the font unloaded") {
  const std::filesystem::path Dir =
      std::filesystem::current_path() / "uifont_test_files";
  std::filesystem::create_directories(Dir);
  const std::filesystem::path Empty = Dir / "empty.ttf";
  const std::filesystem::path Short = Dir / "short.ttf";
  const std::filesystem::path Text = Dir / "text.ttf";
  { std::ofstream(Empty, std::ios::binary); }
  { std::ofstream(Short, std::ios::binary) << "ttf"; }
  {
    std::ofstream(Text, std::ios::binary)
        << "this is plainly not a TrueType font, only some words";
  }

  for (const std::filesystem::path& File :
       {Dir / "missing.ttf", Empty, Short, Text}) {
    UiFont Font;
    std::string Error;
    CHECK_FALSE(Font.Load(File, &Error));
    CHECK_FALSE(Font.IsLoaded());
    CHECK(Error.find(File.string()) != std::string::npos);
    // and a null Error is allowed
    CHECK_FALSE(Font.Load(File, nullptr));
  }
  std::filesystem::remove_all(Dir);
}

TEST_CASE("UiFont - a failed load after a good one leaves it unloaded") {
  UiFont Font;
  std::string Error;
  REQUIRE(Font.Load(UiFont::DefaultPath(), &Error));
  CHECK(Font.IsLoaded());
  CHECK_FALSE(Font.Load(UiFont::DefaultPath().parent_path() / "none.ttf",
                        &Error));
  CHECK_FALSE(Font.IsLoaded());
}
