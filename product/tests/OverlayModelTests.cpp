// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "ActionCommand.h"
#include "EventQueue.h"
#include "OverlayController.h"
#include "OverlayModel.h"
#include "OgreReference.h"
#include "RenderSystem.h"
#include "RenderColours.h"
#include "SharedInputEvent.h"
#include "UiDrawList.h"
#include "UiFont.h"
#include "UnitIndicatorController.h"
#include "UnitRenderEvent.h"
#include "ViewPortController.h"

// the overlays are kept as plain data, laid out, measured and hit tested in
// the model, which is drawn as it is (UiDrawList.h). these check the model on
// its own, the font measuring against Ogre's own font, what is drawn of it,
// and that the controller's handlers change it as they should

namespace {
UiElement Panel(const std::string& Name, const std::string& Overlay,
                float Left, float Top, float Width, float Height,
                const std::string& Parent = "") {
  UiElement Element;
  Element.Name = Name;
  Element.Overlay = Overlay;
  Element.Parent = Parent;
  Element.Left = Left;
  Element.Top = Top;
  Element.Width = Width;
  Element.Height = Height;
  Element.Material = "RED";
  return Element;
}

OverlayController& Controller() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  return *RS.GetOverlayController();
}
}  // namespace

TEST_CASE("OverlayModel - elements go in their overlay or their parent, and "
          "names are global") {
  OverlayModel Model;
  CHECK(Model.AddOverlay("A", nullptr));
  CHECK_FALSE(Model.AddOverlay("A", nullptr));
  CHECK(Model.AddOverlay("B", nullptr));

  CHECK(Model.AddElement(Panel("Box", "A", 0.1f, 0.1f, 0.2f, 0.2f)) !=
        nullptr);
  CHECK(Model.AddElement(Panel("Fill", "A", 0.f, 0.f, 0.1f, 0.1f, "Box")) !=
        nullptr);
  CHECK(Model.FindOverlay("A")->Elements ==
        std::vector<std::string>{"Box"});
  CHECK(Model.Find("Box")->Children == std::vector<std::string>{"Fill"});

  // taken in another overlay, an overlay that doesn't exist, a parent that
  // doesn't, one in another overlay, and one that is text
  CHECK(Model.AddElement(Panel("Box", "B", 0.f, 0.f, 1.f, 1.f)) == nullptr);
  CHECK(Model.AddElement(Panel("Lost", "C", 0.f, 0.f, 1.f, 1.f)) == nullptr);
  CHECK(Model.AddElement(Panel("Orphan", "A", 0.f, 0.f, 1.f, 1.f, "Nope")) ==
        nullptr);
  CHECK(Model.AddElement(Panel("Across", "B", 0.f, 0.f, 1.f, 1.f, "Box")) ==
        nullptr);
  UiElement Text = Panel("Label", "A", 0.f, 0.f, 0.1f, 0.1f, "Box");
  Text.Kind = UiElementKind::Text;
  REQUIRE(Model.AddElement(Text) != nullptr);
  CHECK(Model.AddElement(Panel("InText", "A", 0.f, 0.f, 1.f, 1.f, "Label")) ==
        nullptr);
  CHECK(Model.OverlayOrder() == std::vector<std::string>{"A", "B"});
}

TEST_CASE("OverlayModel - a child is placed from its parent's corner, and a "
          "hit test takes the edges and not hidden elements") {
  OverlayModel Model;
  Model.AddOverlay("A", nullptr);
  Model.AddElement(Panel("Outer", "A", 0.2f, 0.3f, 0.4f, 0.4f));
  Model.AddElement(Panel("Inner", "A", 0.1f, 0.05f, 0.1f, 0.1f, "Outer"));

  const UiBox Box = Model.DerivedBox("Inner");
  CHECK(Box.Left == doctest::Approx(0.3f));
  CHECK(Box.Top == doctest::Approx(0.35f));
  CHECK(Box.Width == doctest::Approx(0.1f));
  CHECK(Box.Height == doctest::Approx(0.1f));

  CHECK(Model.Contains("Outer", 0.2f, 0.3f));
  CHECK(Model.Contains("Outer", 0.6f, 0.7f));
  CHECK_FALSE(Model.Contains("Outer", 0.61f, 0.5f));
  CHECK(Model.Contains("Inner", 0.35f, 0.4f));
  CHECK_FALSE(Model.Contains("Inner", 0.25f, 0.4f));
  CHECK_FALSE(Model.Contains("Missing", 0.5f, 0.5f));

  Model.Find("Outer")->Visible = false;
  CHECK_FALSE(Model.Contains("Outer", 0.4f, 0.5f));
}

// each printable ASCII glyph's advance in DejaVu Sans, codes 33 to 126, in
// whole pixels at the 32 pixels to the em UiFont renders at (24 pt, 96 dpi):
// the font's own advance in its 2048 units to the em, scaled and rounded as
// hinting rounds it. a zero is 1303 units, 20.4 pixels, so 20
constexpr int kDejaVuAdvancePixels[94] = {
    13, 15, 27, 20, 30, 25, 9,  12, 12, 16, 27, 10, 12, 10, 11, 20,
    20, 20, 20, 20, 20, 20, 20, 20, 20, 11, 11, 27, 27, 27, 17, 32,
    22, 22, 22, 25, 20, 18, 25, 24, 9,  9,  21, 18, 28, 24, 25, 19,
    25, 22, 20, 20, 23, 22, 32, 22, 20, 22, 12, 11, 12, 27, 16, 16,
    20, 20, 18, 20, 20, 11, 20, 20, 9,  9,  19, 9,  31, 20, 20, 20,
    20, 13, 17, 13, 20, 19, 26, 19, 19, 17, 20, 11, 20, 27};

// Ogre's "tallest glyph" for DejaVu Sans at that size, in pixels, which
// every advance is a fraction of (see UiFont.h)
constexpr float kDejaVuMaxHeightPixels = 40.f;

static float DejaVuAdvance(char Character) {
  return static_cast<float>(kDejaVuAdvancePixels[Character - 33]) /
         kDejaVuMaxHeightPixels;
}

TEST_CASE("UiFont - every glyph is its hinted width over the tallest glyph, "
         "as Ogre measured a font") {
  UiFont Font;
  std::string Why;
  REQUIRE_MESSAGE(Font.Load(UiFont::DefaultPath(), &Why), Why);

  for (int Code = 33; Code <= 126; ++Code) {
    CAPTURE(Code);
    CHECK(Font.Advance(static_cast<unsigned char>(Code)) ==
          doctest::Approx(DejaVuAdvance(static_cast<char>(Code))));
  }
  // a space, and anything past ASCII, is as wide as a zero
  CHECK(Font.Advance(' ') == Font.Advance('0'));
  CHECK(Font.Advance(0xE9) == Font.Advance('0'));
  CHECK(Font.Advance('\t') == Font.Advance('0'));
}

TEST_CASE("UiFont - the digits are all one width, so a changing number "
         "doesn't shift the text after it") {
  UiFont Font;
  REQUIRE(Font.Load(UiFont::DefaultPath(), nullptr));
  for (char Digit = '1'; Digit <= '9'; ++Digit) {
    CAPTURE(Digit);
    CHECK_EQ(Font.Advance(Digit), Font.Advance('0'));
  }
  CHECK_GT(Font.Advance('W'), Font.Advance('i'));
}

TEST_CASE("UiFont - a caption is as wide as Ogre's text area laid it out") {
  UiFont Font;
  REQUIRE(Font.Load(UiFont::DefaultPath(), nullptr));

  // what OverlayController measured with Ogre: advances, a space taking a
  // zero's, times the character height and the viewport's height over width
  const std::string Caption = "Play Game 1234";
  const float CharHeight = 0.025f;
  for (float Aspect : {16.f / 9.f, 8.f / 9.f, 1.f}) {
    CAPTURE(Aspect);
    float Advance = 0.f;
    for (char Character : Caption) {
      Advance += DejaVuAdvance(Character == ' ' ? '0' : Character);
    }
    CHECK(Font.MeasureWidth(Caption, CharHeight, Aspect) ==
          doctest::Approx(Advance * CharHeight / Aspect));
  }
  CHECK(Font.MeasureWidth("", CharHeight, 1.f) == 0.f);
  CHECK(UiFont().MeasureWidth(Caption, CharHeight, 1.f) == 0.f);
}

namespace {
// what is drawn of an element over Viewport is what the model says: shown or
// not as it says, a panel's quad over its box in its material's colour, and
// text from its corner
void CheckDrawn(const OverlayController& Control, const std::string& Name,
                const ViewPortController* Viewport = nullptr) {
  CAPTURE(Name);
  const OverlayModel& Model = Control.GetModel();
  const UiElement* Element = Model.Find(Name);
  REQUIRE(Element != nullptr);
  const UiDrawList List =
      BuildUiDrawList(Model, Viewport, Control.GetFont(), 1.5f);
  const auto At = std::find(List.Drawn.begin(), List.Drawn.end(), Name);

  bool Shows = true;
  for (const UiElement* Up = Element; Up != nullptr;
       Up = Up->Parent.empty() ? nullptr : Model.Find(Up->Parent)) {
    Shows = Shows && Up->Visible;
  }
  Rgba Colour;
  const bool IsPanel = Element->Kind == UiElementKind::Panel;
  if (IsPanel && (Element->Transparent ||
                  !RenderColours::FlatColour(Element->Material, &Colour))) {
    Shows = false;
  }
  REQUIRE((At != List.Drawn.end()) == Shows);
  if (!Shows) {
    return;
  }

  // the elements drawn before it of the same kind say where its first
  // vertex is: six to a quad, a quad to a panel or a glyph
  const UiBox Box = Model.DerivedBox(Name);
  size_t Before = 0;
  for (auto It = List.Drawn.begin(); It != At; ++It) {
    const UiElement* Other = Model.Find(*It);
    if (Other->Kind != Element->Kind) continue;
    if (IsPanel) {
      ++Before;
      continue;
    }
    for (char Character : Other->Caption) {
      Before += Control.GetFont().Glyph(static_cast<unsigned char>(Character),
                                        nullptr)
                    ? 1
                    : 0;
    }
  }
  if (IsPanel) {
    const UiColourVertex& TopLeft = List.Colour.at(Before * 6);
    const UiColourVertex& BottomRight = List.Colour.at(Before * 6 + 2);
    CHECK(TopLeft.X == Box.Left);
    CHECK(TopLeft.Y == Box.Top);
    CHECK(BottomRight.X == doctest::Approx(Box.Left + Box.Width));
    CHECK(BottomRight.Y == doctest::Approx(Box.Top + Box.Height));
    CHECK(TopLeft.Abgr == PackAbgr(Colour.R, Colour.G, Colour.B, Colour.A));
  } else if (!Element->Centred) {
    const UiTextVertex& TopLeft = List.Text.at(Before * 6);
    CHECK(TopLeft.X == Box.Left);
    CHECK(TopLeft.Y == Box.Top);
    CHECK(TopLeft.Abgr == PackAbgr(1.f, 1.f, 1.f, 1.f));
  }
}

ActionContext At(float X, float Y, int Thread) {
  return ActionContext(X, Y, true, Thread, nullptr);
}
}  // namespace

TEST_CASE("OverlayController - a button is laid out in the model, drawn "
          "from it, and pressed by the model's hit test") {
  OverlayController& Control = Controller();
  const int Thread = 901;
  const std::string Overlay = "UI_Overlay_" + std::to_string(Thread);
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  REQUIRE(Control.GetModel().FindOverlay(Overlay) != nullptr);

  Control.AddBox(OverlayAddBoxEvent({0.1f, 0.1f}, {0.2f, 0.1f}, "T901_Button",
                                    "RED", Overlay));
  Control.AddTextToPanel(OverlayAddTextToPanelEvent(
      "T901_Button", "T901_Caption", "Play", "WHITE", {0.02f, 0.03f},
      {0.1f, 0.05f}));
  CHECK(Control.GetModel().FindOverlay(Overlay)->Visible);
  CheckDrawn(Control, "T901_Button");
  CheckDrawn(Control, "T901_Caption");
  const UiBox Caption = Control.GetModel().DerivedBox("T901_Caption");
  CHECK(Caption.Left == doctest::Approx(0.12f));
  CHECK(Caption.Top == doctest::Approx(0.13f));

  int Presses = 0;
  float PressX = 0.f;
  EventQueue Queue;
  Control.RegisterOnPressCallBack(RegisterOnPressCallBackEvent(
      Overlay, "T901_Button",
      [&](EventQueue&, float X, float) {
        ++Presses;
        PressX = X;
      },
      &Queue));

  // a cursor over it highlights it, off it puts the colour back
  Control.OverlayCursorCheck(CursorMovementEvent({0, 0}, {0.2f, 0.15f},
                                                 Thread, nullptr));
  CHECK_EQ(Control.GetModel().Find("T901_Button")->Material, "BLUE");
  CheckDrawn(Control, "T901_Button");
  Control.OverlayCursorCheck(CursorMovementEvent({0, 0}, {0.5f, 0.5f}, Thread,
                                                 nullptr));
  CHECK_EQ(Control.GetModel().Find("T901_Button")->Material, "RED");

  // pressed inside, and on the edge, but not outside, or by another player
  Control.OverlayPressedCheck(PressActionCommand(At(0.25f, 0.15f, Thread),
                                                 false));
  CHECK_EQ(Presses, 1);
  CHECK(PressX == 0.25f);
  CHECK_EQ(Control.GetModel().Find("T901_Button")->Material, "PURPLE");
  CheckDrawn(Control, "T901_Button");
  Control.OverlayPressedCheck(PressActionCommand(At(0.3f, 0.2f, Thread),
                                                 false));
  CHECK_EQ(Presses, 2);
  Control.OverlayPressedCheck(PressActionCommand(At(0.31f, 0.15f, Thread),
                                                 false));
  Control.OverlayPressedCheck(PressActionCommand(At(0.25f, 0.15f, 902),
                                                 false));
  Control.OverlayPressedCheck(PressActionCommand(At(0.25f, 0.15f, Thread),
                                                 true));
  CHECK_EQ(Presses, 2);

  // hidden, it can't be pressed
  Control.ChangeOverlayVisibility(
      ChangeOverlayVisibilityEvent(Overlay, "T901_Button", false));
  CheckDrawn(Control, "T901_Button");
  Control.OverlayPressedCheck(PressActionCommand(At(0.25f, 0.15f, Thread),
                                                 false));
  CHECK_EQ(Presses, 2);
  Control.ChangeOverlayVisibility(
      ChangeOverlayVisibilityEvent(Overlay, "T901_Button", true));

  // moved, it is pressed where it went
  Control.EditPanel(OverlayEditPanelEvent("T901_Button", Overlay,
                                          {0.2f, 0.1f}, {0.6f, 0.6f}));
  CheckDrawn(Control, "T901_Button");
  Control.OverlayPressedCheck(PressActionCommand(At(0.25f, 0.15f, Thread),
                                                 false));
  CHECK_EQ(Presses, 2);
  Control.OverlayPressedCheck(PressActionCommand(At(0.7f, 0.65f, Thread),
                                                 false));
  CHECK_EQ(Presses, 3);
}

TEST_CASE("OverlayController - text keeps its caption and its own panel in "
          "step, and a panel fits around its text") {
  OverlayController& Control = Controller();
  const std::string Overlay = "T903_Overlay";
  Control.CreateOverlay(CreateOverlayEvent(Overlay));

  Control.AddText(OverlayAddTextEvent({0.05f, 0.05f}, {0.3f, 0.05f},
                                      "T903_Label", "WHITE", Overlay, "FPS"));
  CheckDrawn(Control, "T903_Label");
  CheckDrawn(Control, "T903_Label_Panel");
  Control.EditText(OverlayEditTextEvent("T903_Label", Overlay, {0.1f, 0.2f},
                                        {-1.f, -1.f}, "USE_OLD", "FPS - 60"));
  const UiElement* Label = Control.GetModel().Find("T903_Label");
  CHECK_EQ(Label->Caption, "FPS - 60");
  // drawn in the font's colour, white, so it has no material of its own
  CHECK(Label->Material.empty());
  CHECK(Control.GetModel().Find("T903_Label_Panel")->Left == 0.1f);
  CheckDrawn(Control, "T903_Label");
  CheckDrawn(Control, "T903_Label_Panel");

  Control.AddBox(OverlayAddBoxEvent({0.f, 0.f}, {0.1f, 0.1f}, "T903_Box",
                                    "RED", Overlay));
  Control.AddTextToPanel(OverlayAddTextToPanelEvent(
      "T903_Box", "T903_BoxText", "Settings", "WHITE", {0.f, 0.f},
      {0.1f, 0.1f}));
  Control.FitPanelToText(OverlayFitPanelToTextEvent(
      "T903_Box", "T903_BoxText", Overlay, {0.5f, 0.4f}, {0.01f, 0.005f}));

  // centred on the point, as wide as the caption with padding either side
  const UiElement* Box = Control.GetModel().Find("T903_Box");
  const UiElement* Text = Control.GetModel().Find("T903_BoxText");
  CHECK(Box->Width >= 0.02f);
  CHECK(Box->Height == doctest::Approx(0.025f + 0.01f));
  CHECK(Box->Left + Box->Width * 0.5f == doctest::Approx(0.5f));
  CHECK(Box->Top + Box->Height * 0.5f == doctest::Approx(0.4f));
  CHECK(Text->Centred);
  CHECK(Text->Left == doctest::Approx(Box->Width * 0.5f));
  CheckDrawn(Control, "T903_Box");
  CheckDrawn(Control, "T903_BoxText");
}

TEST_CASE("OverlayController - a box inside a panel is drawn but never "
          "pressed itself") {
  OverlayController& Control = Controller();
  const int Thread = 904;
  const std::string Overlay = "UI_Overlay_" + std::to_string(Thread);
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  Control.AddBox(OverlayAddBoxEvent({0.1f, 0.1f}, {0.4f, 0.05f}, "T904_Track",
                                    "BLACK", Overlay));
  Control.AddBoxToPanel(OverlayAddBoxToPanelEvent(
      "T904_Track", "T904_Fill", "GREEN", {0.f, 0.f}, {0.2f, 0.05f}));
  CheckDrawn(Control, "T904_Fill");
  CHECK(Control.GetModel().FindOverlay(Overlay)->Elements ==
        std::vector<std::string>{"T904_Track"});

  int Presses = 0;
  EventQueue Queue;
  Control.RegisterOnPressCallBack(RegisterOnPressCallBackEvent(
      Overlay, "T904_Track", [&](EventQueue&, float, float) { ++Presses; },
      &Queue, /*HighlightOnPress=*/false));
  Control.OverlayPressedCheck(PressActionCommand(At(0.15f, 0.12f, Thread),
                                                 false));
  CHECK_EQ(Presses, 1);
  // no highlight asked for, so the track keeps its colour
  CHECK_EQ(Control.GetModel().Find("T904_Track")->Material, "BLACK");

  Control.EditPanel(OverlayEditPanelEvent("T904_Fill", Overlay,
                                          {0.3f, 0.05f}));
  CHECK(Control.GetModel().Find("T904_Fill")->Width == 0.3f);
  CheckDrawn(Control, "T904_Fill");
}

TEST_CASE("UnitIndicatorController - a health bar is laid out in the overlay "
          "model over its unit, and hidden when the unit drops out") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  OverlayController& Control = *RS.GetOverlayController();
  ViewPortController* ViewPort = RS.CreateViewPort();
  ViewPort->RegisterControllingDevice(nullptr, 97);
  ViewPort->SetOrbitDistanceLimits(1.f, 100.f);
  ViewPort->InitOrbitCamera(Vec3::Zero(), 5.f);

  UnitIndicatorController Bars(&Control, nullptr);
  UnitIndicatorEntry Hurt(entt::entity{1}, Vec3{0.f, 0.f, 0.f},
                          Vec3{0.f, 1.f, 0.f}, 0.5f, 0);
  Hurt.WorldAnchor = Vec3{0.f, 0.f, 0.f};
  // held open by another player's selection, so not on this viewport
  UnitIndicatorEntry Theirs(entt::entity{2}, Vec3{0.f, 0.f, 0.f},
                            Vec3{0.f, 1.f, 0.f}, 1.f, 3);
  Theirs.WorldAnchor = Vec3{0.f, 0.f, 0.f};
  Bars.SyncIndicators(SyncUnitIndicatorsEvent({Hurt, Theirs}));
  Bars.Update({ViewPort});

  const OverlayModel& Model = Control.GetModel();
  const UiOverlay* Overlay = Model.FindOverlay("UNIT_INDICATOR_OVERLAY_97");
  REQUIRE(Overlay != nullptr);
  CHECK(Overlay->Viewport == ViewPort);
  const UiElement* Track = Model.Find("UNIT_BAR_TRACK_97_0");
  const UiElement* Fill = Model.Find("UNIT_BAR_FILL_97_0");
  REQUIRE(Track != nullptr);
  REQUIRE(Fill != nullptr);
  CHECK(Fill->Parent == Track->Name);

  // the point the camera orbits is the middle of the viewport, and the bar
  // is centred above it, its fill drained to half and amber
  CHECK(Track->Visible);
  CHECK(Track->Left + Track->Width * 0.5f == doctest::Approx(0.5f));
  CHECK(Track->Top < 0.5f);
  const UiBox FillBox = Model.DerivedBox(Fill->Name);
  CHECK(FillBox.Left > Track->Left);
  CHECK(Fill->Width == doctest::Approx((Track->Width - 2.f * Fill->Left) *
                                       0.5f));
  CHECK_EQ(Fill->Material, "ORANGE");
  CHECK_FALSE(Model.Find("UNIT_BAR_TRACK_97_1")->Visible);
  CheckDrawn(Control, Track->Name, ViewPort);
  CheckDrawn(Control, Fill->Name, ViewPort);
  // over its own viewport and no other
  const UiDrawList Elsewhere =
      BuildUiDrawList(Model, nullptr, Control.GetFont(), 1.5f);
  CHECK(std::find(Elsewhere.Drawn.begin(), Elsewhere.Drawn.end(),
                  Track->Name) == Elsewhere.Drawn.end());

  // a pool of tracks, made once. the overlay isn't a player's UI_Overlay_,
  // so no hit test visits it and a press never lands on a bar
  CHECK_EQ(Overlay->Elements.size(), 32);

  Bars.SyncIndicators(SyncUnitIndicatorsEvent({}));
  Bars.Update({ViewPort});
  CHECK_FALSE(Track->Visible);
  CheckDrawn(Control, Track->Name, ViewPort);
}
