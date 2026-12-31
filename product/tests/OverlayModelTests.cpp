// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <RmlUi/Core.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include "engine/core/EventQueue.h"
#include "engine/input/InputCommand.h"
#include "engine/ui/OverlayController.h"
#include "engine/ui/OverlayModel.h"
#include "engine/ui/UiStyle.h"
#include "engine/render/RenderSystem.h"
#include "engine/render/RenderColours.h"
#include "engine/input/SharedInputEvent.h"
#include "render/UnitIndicatorController.h"
#include "sim/UnitRenderEvent.h"
#include "engine/render/ViewPortController.h"
#include "engine/ui/OverlayName.h"

// the overlays are kept as plain data, laid out and hit tested in the model,
// which RmlUi draws as it is (OverlayMirror.h) and measures captions for.
// these check the model on its own, the captions RmlUi measures, that what
// RmlUi lays out is what the model says, and that the controller's handlers
// change the model as they should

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

TEST_CASE("OverlayMirror - a caption is measured as RmlUi lays it out: "
          "longer is wider, and nothing is no width") {
  OverlayController& Control = Controller();
  const std::string Overlay = "T905_Overlay";
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  auto Measure = [&](const std::string& Name, const std::string& Caption) {
    Control.AddBox(OverlayAddBoxEvent({0.f, 0.f}, {0.f, 0.f}, Name + "_Box",
                                      "RED", Overlay));
    Control.AddTextToPanel(OverlayAddTextToPanelEvent(
        Name + "_Box", Name + "_Fit", Caption, "WHITE", {0.f, 0.f},
        {0.f, 0.f}));
    Control.FitPanelToText(OverlayFitPanelToTextEvent(
        Name + "_Box", Name + "_Fit", Overlay, {0.5f, 0.5f}, {0.f, 0.f}));
    return Control.GetModel().Find(Name + "_Box")->Width;
  };
  const float Play = Measure("T905_Play", "Play");
  CHECK_GT(Play, 0.f);
  CHECK_GT(Measure("T905_PlayGame", "Play Game"), Play);
  CHECK_EQ(Measure("T905_Empty", ""), 0.f);
}

namespace {
// what RmlUi draws of an element is what the model says: in the context of
// its overlay's viewport (or the shared one), shown or not as it and its
// parents are, over its box, a panel in its material's colour and text in
// its own colour (white unless given one) with its caption
void CheckDrawn(const OverlayController& Control, const std::string& Name,
                ViewPortController* Viewport = nullptr) {
  CAPTURE(Name);
  RenderSystem& RS = RenderSystem::GetInstance();
  const OverlayModel& Model = Control.GetModel();
  const UiElement* Element = Model.Find(Name);
  REQUIRE(Element != nullptr);
  Rml::Element* Drawn = Control.FindDrawn(Name);
  REQUIRE(Drawn != nullptr);
  Rml::Context* Context = Drawn->GetContext();
  CHECK_EQ(Context, Viewport != nullptr ? RS.GetUiContext(Viewport)
                                        : RS.GetSharedUiContext());
  Context->Update();

  bool Shows = true;
  for (const UiElement* Up = Element; Up != nullptr;
       Up = Up->Parent.empty() ? nullptr : Model.Find(Up->Parent)) {
    Shows = Shows && Up->Visible;
  }
  CHECK_EQ(Drawn->IsVisible(true), Shows);
  if (!Shows) {
    return;
  }

  // within a pixel, as RmlUi rounds the layout to them
  const Rml::Vector2i Size = Context->GetDimensions();
  const UiBox Box = Model.DerivedBox(Name);
  const float Left = Element->Centred ? Box.Left - Box.Width * 0.5f : Box.Left;
  const Rml::Vector2f Offset = Drawn->GetAbsoluteOffset(Rml::BoxArea::Border);
  const Rml::Vector2f Extent = Drawn->GetBox().GetSize(Rml::BoxArea::Border);
  CHECK(std::abs(Offset.x - Left * Size.x) <= 1.f);
  CHECK(std::abs(Offset.y - Box.Top * Size.y) <= 1.f);
  CHECK(std::abs(Extent.x - Box.Width * Size.x) <= 1.f);
  CHECK(std::abs(Extent.y - Box.Height * Size.y) <= 1.f);

  if (Element->Kind == UiElementKind::Panel) {
    Rgba Colour;
    const Rml::Colourb Background =
        Drawn->GetProperty<Rml::Colourb>("background-color");
    if (Element->Transparent ||
        !RenderColours::FlatColour(Element->Material, &Colour)) {
      CHECK_EQ(Background.alpha, 0);
    } else {
      CHECK_EQ(Background.red, static_cast<int>(Colour.R * 255.f + 0.5f));
      CHECK_EQ(Background.green, static_cast<int>(Colour.G * 255.f + 0.5f));
      CHECK_EQ(Background.blue, static_cast<int>(Colour.B * 255.f + 0.5f));
      CHECK_EQ(Background.alpha, 255);
    }
    // a border's colour never follows the highlight
    if (Element->Bordered) {
      Rgba Edge;
      REQUIRE(RenderColours::FlatColour(UiStyle::Game().BorderColour, &Edge));
      const Rml::Colourb EdgeDrawn =
          Drawn->GetProperty<Rml::Colourb>("border-top-color");
      CHECK_EQ(EdgeDrawn.red, static_cast<int>(Edge.R * 255.f + 0.5f));
      CHECK_EQ(EdgeDrawn.green, static_cast<int>(Edge.G * 255.f + 0.5f));
      CHECK_EQ(EdgeDrawn.blue, static_cast<int>(Edge.B * 255.f + 0.5f));
      CHECK_GT(Drawn->GetBox().GetEdge(Rml::BoxArea::Border, Rml::BoxEdge::Top),
               0.f);
    } else {
      CHECK(Drawn->GetBox().GetEdge(Rml::BoxArea::Border, Rml::BoxEdge::Top) ==
            0.f);
    }
  } else {
    CHECK_EQ(Drawn->GetInnerRML(),
             Rml::StringUtilities::EncodeRml(Element->Caption));
    // white, unless it was given a colour of its own
    Rgba Ink{1.f, 1.f, 1.f, 1.f};
    if (!Element->TextColour.empty()) {
      REQUIRE(RenderColours::FlatColour(Element->TextColour, &Ink));
    }
    const Rml::Colourb Written = Drawn->GetProperty<Rml::Colourb>("color");
    CHECK_EQ(Written.red, static_cast<int>(Ink.R * 255.f + 0.5f));
    CHECK_EQ(Written.green, static_cast<int>(Ink.G * 255.f + 0.5f));
    CHECK_EQ(Written.blue, static_cast<int>(Ink.B * 255.f + 0.5f));
  }
}

ActionContext At(float X, float Y, int Thread) {
  return ActionContext(X, Y, true, Thread, nullptr);
}
}  // namespace

TEST_CASE("OverlayController - a button is laid out in the model, drawn "
          "from it by RmlUi, and pressed by the model's hit test") {
  OverlayController& Control = Controller();
  const int Thread = 901;
  const std::string Overlay = PlayerOverlayName(Thread);
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  REQUIRE(Control.GetModel().FindOverlay(Overlay) != nullptr);

  Control.AddBox(OverlayAddBoxEvent({0.1f, 0.1f}, {0.2f, 0.1f}, "T901_Button",
                                    "RED", Overlay, true));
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
  CHECK_EQ(Control.GetModel().Find("T901_Button")->Material,
           UiStyle::Game().HoverColour);
  CheckDrawn(Control, "T901_Button");
  Control.OverlayCursorCheck(CursorMovementEvent({0, 0}, {0.5f, 0.5f}, Thread,
                                                 nullptr));
  CHECK_EQ(Control.GetModel().Find("T901_Button")->Material, "RED");

  // pressed inside, and on the edge, but not outside, or by another player
  Control.OverlayPressedCheck(PressActionCommand(At(0.25f, 0.15f, Thread),
                                                 false));
  CHECK_EQ(Presses, 1);
  CHECK(PressX == 0.25f);
  CHECK_EQ(Control.GetModel().Find("T901_Button")->Material,
           UiStyle::Game().PressedColour);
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

// the input side reports a press once on the button going down, then again
// on each cursor move while it stays down (a hold repeat, for held drags).
// the UI must answer the press itself once - a wobble over other elements
// while held is not a press on them
TEST_CASE("OverlayController - a hold repeat fires nothing and a release "
          "fires nothing, so one press acts once") {
  OverlayController& Control = Controller();
  const int Thread = 905;
  const std::string Overlay = PlayerOverlayName(Thread);
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  REQUIRE(Control.GetModel().FindOverlay(Overlay) != nullptr);

  Control.AddBox(OverlayAddBoxEvent({0.1f, 0.1f}, {0.2f, 0.1f}, "T905_Button",
                                    "RED", Overlay, true));
  Control.AddBox(OverlayAddBoxEvent({0.6f, 0.1f}, {0.2f, 0.1f}, "T905_Other",
                                    "RED", Overlay, true));

  int Presses = 0;
  int OtherPresses = 0;
  EventQueue Queue;
  Control.RegisterOnPressCallBack(RegisterOnPressCallBackEvent(
      Overlay, "T905_Button",
      [&](EventQueue&, float, float) { ++Presses; }, &Queue));
  Control.RegisterOnPressCallBack(RegisterOnPressCallBackEvent(
      Overlay, "T905_Other",
      [&](EventQueue&, float, float) { ++OtherPresses; }, &Queue));

  // the cursor rests on the button before it clicks, as a real one does
  Control.OverlayCursorCheck(CursorMovementEvent({0, 0}, {0.15f, 0.15f},
                                                 Thread, nullptr));

  // the press itself, then the cursor wobbling while the button is still
  // down: over the same button, across the other one, and over empty space
  Control.OverlayPressedCheck(
      PressActionCommand(At(0.15f, 0.15f, Thread), false));
  Control.OverlayPressedCheck(
      PressActionCommand(At(0.2f, 0.12f, Thread), false, true));
  Control.OverlayPressedCheck(
      PressActionCommand(At(0.7f, 0.15f, Thread), false, true));
  Control.OverlayPressedCheck(
      PressActionCommand(At(0.45f, 0.5f, Thread), false, true));
  Control.OverlayPressedCheck(
      PressActionCommand(At(0.7f, 0.15f, Thread), false, true));
  CHECK_EQ(Presses, 1);
  CHECK_EQ(OtherPresses, 0);
  // the button held keeps its pressed look, wherever the cursor wobbled
  CHECK_EQ(Control.GetModel().Find("T905_Button")->Material,
           UiStyle::Game().PressedColour);

  // the release ends the press without firing, and a fresh press after it
  // fires once more
  Control.OverlayPressedCheck(
      PressActionCommand(At(0.15f, 0.15f, Thread), true));
  CHECK_EQ(Presses, 1);
  // let go over it, it reads as hovered again, pressed state gone
  CHECK_EQ(Control.GetModel().Find("T905_Button")->Material,
           UiStyle::Game().HoverColour);
  Control.OverlayPressedCheck(
      PressActionCommand(At(0.15f, 0.15f, Thread), false));
  CHECK_EQ(Presses, 2);

  // a repeat from another player's cursor never presses this overlay either
  Control.OverlayPressedCheck(
      PressActionCommand(At(0.15f, 0.15f, 906), false, true));
  CHECK_EQ(Presses, 2);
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

namespace {
// a button fitted to its caption in Overlay, its padding {PadX, PadY} in
// viewport heights
void FitButton(OverlayController& Control, const std::string& Overlay,
               const std::string& Name, const std::string& Caption,
               float PadX, float PadY) {
  Control.AddBox(OverlayAddBoxEvent({0.f, 0.f}, {0.f, 0.f}, Name, "RED",
                                    Overlay));
  Control.AddTextToPanel(OverlayAddTextToPanelEvent(
      Name, Name + "_Text", Caption, "WHITE", {0.f, 0.f}, {0.f, 0.f}));
  Control.FitPanelToText(OverlayFitPanelToTextEvent(
      Name, Name + "_Text", Overlay, {0.5f, 0.5f}, {PadX, PadY}));
}

// lays Context out at Width x Height as a frame drawing it would, refitting
// what it holds
void Resize(OverlayController& Control, Rml::Context* Context, int Width,
            int Height) {
  Context->SetDimensions(Rml::Vector2i(Width, Height));
  Control.RefitContext(Context);
  Context->Update();
}

// the button's box in pixels of its context, and the caption's drawn width
struct FittedPixels {
  float BoxWidth;
  float BoxHeight;
  float Caption;
};
FittedPixels Pixels(const OverlayController& Control, const std::string& Name) {
  const UiElement* Box = Control.GetModel().Find(Name);
  Rml::Element* Text = Control.FindDrawn(Name + "_Text");
  const Rml::Vector2i Size = Text->GetContext()->GetDimensions();
  return {Box->Width * Size.x, Box->Height * Size.y,
          static_cast<float>(Rml::ElementUtilities::GetStringWidth(
              Text, Control.GetModel().Find(Name + "_Text")->Caption))};
}
}  // namespace

TEST_CASE("OverlayController - a fitted button wraps its caption whatever "
          "size or shape its viewport is laid out at") {
  RenderSystem& RS = RenderSystem::GetInstance();
  OverlayController& Control = Controller();
  ViewPortController* Viewport = RS.CreateViewPort();
  const std::string Overlay = "T906_Overlay";
  Control.CreateOverlay(CreateOverlayEvent(Overlay, nullptr, Viewport));
  const float PadX = 0.015f;
  const float PadY = 0.008f;
  FitButton(Control, Overlay, "T906_Button", "Play Game", PadX, PadY);
  Rml::Context* Context = Control.FindDrawn("T906_Button")->GetContext();
  REQUIRE_EQ(Context, RS.GetUiContext(Viewport));

  // full screen, split side by side, then split top and bottom. the caption
  // and its padding are sized in viewport heights, so in pixels the box is
  // the drawn caption plus padding either side, every time
  const Rml::Vector2i Shapes[] = {{1600, 900}, {800, 900}, {1600, 450}};
  for (const Rml::Vector2i& Shape : Shapes) {
    CAPTURE(Shape.x);
    CAPTURE(Shape.y);
    Resize(Control, Context, Shape.x, Shape.y);
    const FittedPixels Fit = Pixels(Control, "T906_Button");
    CHECK_GT(Fit.Caption, 0.f);
    CHECK(Fit.BoxWidth ==
          doctest::Approx(Fit.Caption + 2.f * PadX * Shape.y).epsilon(0.001));
    CHECK(Fit.BoxHeight ==
          doctest::Approx((0.025f + 2.f * PadY) * Shape.y).epsilon(0.001));
    CheckDrawn(Control, "T906_Button", Viewport);
    CheckDrawn(Control, "T906_Button_Text", Viewport);
  }

  // halving the width leaves the text the same size, so the box keeps its
  // pixels and doubles its share of the viewport
  Resize(Control, Context, 1600, 900);
  const float FullWidth = Control.GetModel().Find("T906_Button")->Width;
  Resize(Control, Context, 800, 900);
  CHECK(Control.GetModel().Find("T906_Button")->Width ==
        doctest::Approx(FullWidth * 2.f).epsilon(0.001));
  // and it stays centred where it was asked to be
  const UiElement* Box = Control.GetModel().Find("T906_Button");
  CHECK(Box->Left + Box->Width * 0.5f == doctest::Approx(0.5f));
  CHECK(Box->Top + Box->Height * 0.5f == doctest::Approx(0.5f));
}

TEST_CASE("OverlayController - a refit touches only the context that was "
          "resized, and a fit sent again replaces the old one") {
  RenderSystem& RS = RenderSystem::GetInstance();
  OverlayController& Control = Controller();
  ViewPortController* Viewport = RS.CreateViewPort();
  const std::string Own = "T907_Own";
  const std::string Shared = "T907_Shared";
  Control.CreateOverlay(CreateOverlayEvent(Own, nullptr, Viewport));
  Control.CreateOverlay(CreateOverlayEvent(Shared));
  FitButton(Control, Own, "T907_Mine", "Options", 0.01f, 0.01f);
  FitButton(Control, Shared, "T907_Everyone", "Options", 0.01f, 0.01f);
  Rml::Context* OwnContext = Control.FindDrawn("T907_Mine")->GetContext();
  REQUIRE_NE(OwnContext, RS.GetSharedUiContext());

  const float SharedWidth = Control.GetModel().Find("T907_Everyone")->Width;
  Resize(Control, OwnContext, 640, 900);
  CHECK(Control.GetModel().Find("T907_Everyone")->Width == SharedWidth);

  // a new caption is fitted when the fit is sent again, and the new fit is
  // the one a later resize redoes
  Control.EditText(OverlayEditTextEvent("T907_Mine_Text", Own, {-1.f, -1.f},
                                        {-1.f, -1.f}, "USE_OLD",
                                        "Options and more"));
  Control.FitPanelToText(OverlayFitPanelToTextEvent(
      "T907_Mine", "T907_Mine_Text", Own, {0.25f, 0.75f}, {0.01f, 0.01f}));
  Resize(Control, OwnContext, 1280, 900);
  const FittedPixels Fit = Pixels(Control, "T907_Mine");
  CHECK(Fit.BoxWidth ==
        doctest::Approx(Fit.Caption + 2.f * 0.01f * 900.f).epsilon(0.001));
  const UiElement* Box = Control.GetModel().Find("T907_Mine");
  CHECK(Box->Left + Box->Width * 0.5f == doctest::Approx(0.25f));
  CHECK(Box->Top + Box->Height * 0.5f == doctest::Approx(0.75f));
}

TEST_CASE("OverlayController - an overlay given its viewport after it has "
          "elements is moved off the shared layer onto that viewport") {
  RenderSystem& RS = RenderSystem::GetInstance();
  OverlayController& Control = Controller();
  ViewPortController* Viewport = RS.CreateViewPort();
  ViewPortController* Other = RS.CreateViewPort();
  // as the main menu makes player 1's overlay: no device, so no viewport
  const std::string Overlay = "T909_Overlay";
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  FitButton(Control, Overlay, "T909_Button", "Play", 0.01f, 0.01f);
  Control.AddBoxToPanel(OverlayAddBoxToPanelEvent(
      "T909_Button", "T909_Inner", "GREEN", {0.f, 0.f}, {0.01f, 0.01f}));
  Control.SetVisible("T909_Inner", false);
  REQUIRE_EQ(Control.FindDrawn("T909_Button")->GetContext(),
             RS.GetSharedUiContext());

  // later the player's own UI names it with their device's viewport
  Control.CreateOverlay(CreateOverlayEvent(Overlay, nullptr, Viewport));
  CHECK_EQ(Control.GetModel().FindOverlay(Overlay)->Viewport, Viewport);
  for (const char* Name : {"T909_Button", "T909_Button_Text", "T909_Inner"}) {
    CAPTURE(Name);
    REQUIRE(Control.FindDrawn(Name) != nullptr);
    CHECK_EQ(Control.FindDrawn(Name)->GetContext(), RS.GetUiContext(Viewport));
    CheckDrawn(Control, Name, Viewport);
  }

  // measured again where it is now drawn
  Resize(Control, RS.GetUiContext(Viewport), 500, 1000);
  const FittedPixels Fit = Pixels(Control, "T909_Button");
  CHECK(Fit.BoxWidth ==
        doctest::Approx(Fit.Caption + 2.f * 0.01f * 1000.f).epsilon(0.001));

  // the first viewport it is given sticks
  Control.CreateOverlay(CreateOverlayEvent(Overlay, nullptr, Other));
  CHECK_EQ(Control.GetModel().FindOverlay(Overlay)->Viewport, Viewport);
  CHECK_EQ(Control.FindDrawn("T909_Button")->GetContext(),
           RS.GetUiContext(Viewport));
}

TEST_CASE("OverlayController - an overlay given its viewport before it has "
          "anything in it is drawn there from the start") {
  RenderSystem& RS = RenderSystem::GetInstance();
  OverlayController& Control = Controller();
  ViewPortController* Viewport = RS.CreateViewPort();
  const std::string Overlay = "T910_Overlay";
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  Control.CreateOverlay(CreateOverlayEvent(Overlay, nullptr, Viewport));
  FitButton(Control, Overlay, "T910_Button", "Back", 0.01f, 0.01f);
  CHECK_EQ(Control.FindDrawn("T910_Button")->GetContext(),
           RS.GetUiContext(Viewport));
  CheckDrawn(Control, "T910_Button", Viewport);
}

TEST_CASE("OverlayController - a fit anchored at 0 puts the box's left edge "
          "on the point, at any size") {
  RenderSystem& RS = RenderSystem::GetInstance();
  OverlayController& Control = Controller();
  ViewPortController* Viewport = RS.CreateViewPort();
  const std::string Overlay = "T911_Overlay";
  Control.CreateOverlay(CreateOverlayEvent(Overlay, nullptr, Viewport));
  FitButton(Control, Overlay, "T911_Button", "Destroy", 0.01f, 0.01f);
  Control.FitPanelToText(OverlayFitPanelToTextEvent(
      "T911_Button", "T911_Button_Text", Overlay, {0.3f, 0.6f},
      {0.01f, 0.01f}, 0.f));
  Rml::Context* Context = Control.FindDrawn("T911_Button")->GetContext();
  for (int Width : {1600, 800}) {
    CAPTURE(Width);
    Resize(Control, Context, Width, 900);
    const UiElement* Box = Control.GetModel().Find("T911_Button");
    CHECK(Box->Left == doctest::Approx(0.3f));
    CHECK(Box->Top + Box->Height * 0.5f == doctest::Approx(0.6f));
    const FittedPixels Fit = Pixels(Control, "T911_Button");
    CHECK(Fit.BoxWidth ==
          doctest::Approx(Fit.Caption + 2.f * 0.01f * 900.f).epsilon(0.001));
    CheckDrawn(Control, "T911_Button", Viewport);
    CheckDrawn(Control, "T911_Button_Text", Viewport);
  }
}

TEST_CASE("OverlayController - a fit missing its centre or padding is "
          "refused and never redone") {
  RenderSystem& RS = RenderSystem::GetInstance();
  OverlayController& Control = Controller();
  ViewPortController* Viewport = RS.CreateViewPort();
  const std::string Overlay = "T908_Overlay";
  Control.CreateOverlay(CreateOverlayEvent(Overlay, nullptr, Viewport));
  Control.AddBox(OverlayAddBoxEvent({0.1f, 0.2f}, {0.3f, 0.4f}, "T908_Box",
                                    "RED", Overlay));
  Control.AddTextToPanel(OverlayAddTextToPanelEvent(
      "T908_Box", "T908_Text", "Quit", "WHITE", {0.f, 0.f}, {0.f, 0.f}));
  Control.FitPanelToText(OverlayFitPanelToTextEvent(
      "T908_Box", "T908_Text", Overlay, {0.5f, 0.5f}, {0.01f}));
  Control.FitPanelToText(OverlayFitPanelToTextEvent(
      "T908_Box", "T908_Text", Overlay, {}, {0.01f, 0.01f}));
  Resize(Control, Control.FindDrawn("T908_Box")->GetContext(), 700, 500);

  const UiElement* Box = Control.GetModel().Find("T908_Box");
  CHECK(Box->Left == 0.1f);
  CHECK(Box->Top == 0.2f);
  CHECK(Box->Width == 0.3f);
  CHECK(Box->Height == 0.4f);
  CHECK_FALSE(Control.GetModel().Find("T908_Text")->Centred);
}

TEST_CASE("OverlayController - a box inside a panel is drawn but never "
          "pressed itself") {
  OverlayController& Control = Controller();
  const int Thread = 904;
  const std::string Overlay = PlayerOverlayName(Thread);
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

TEST_CASE("UnitIndicatorController - a banner is laid out where the "
          "simulation would test a click on it, in its owner's colour") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  OverlayController& Control = *RS.GetOverlayController();
  ViewPortController* ViewPort = RS.CreateViewPort();
  ViewPort->RegisterControllingDevice(nullptr, 96);
  ViewPort->SetOrbitDistanceLimits(1.f, 100.f);
  ViewPort->InitOrbitCamera(Vec3::Zero(), 5.f);

  UnitIndicatorController Indicators(&Control, nullptr);
  UnitBanner Mine;
  Mine.Entity = entt::entity{1};
  Mine.Up = Vec3::UnitY();
  Mine.Caption = "CITY";
  Mine.Owner = ViewPort->GetViewerPlayerId();
  Indicators.SyncBanners({Mine});
  Indicators.Update({ViewPort});

  const OverlayModel& Model = Control.GetModel();
  const UiElement* Plate = Model.Find("UNIT_BANNER_PLATE_96_0");
  const UiElement* Caption = Model.Find("UNIT_BANNER_CAPTION_96_0");
  REQUIRE(Plate != nullptr);
  REQUIRE(Caption != nullptr);
  CHECK(Caption->Parent == Plate->Name);
  CHECK_EQ(Caption->Caption, "CITY");

  const std::vector<PlacedBanner> Expected = LayOutBanners(
      {Mine}, ViewPort->TakeCameraSnapshot(), Vec3::Zero(), 0.f);
  REQUIRE_EQ(Expected.size(), 1);
  CHECK(Plate->Visible);
  CHECK(Plate->Left == doctest::Approx(Expected[0].Left));
  CHECK(Plate->Top == doctest::Approx(Expected[0].Top));
  CHECK(Plate->Width == doctest::Approx(Expected[0].Width));
  const std::string OwnColour = Plate->Material;
  CheckDrawn(Control, Plate->Name, ViewPort);
  CheckDrawn(Control, Caption->Name, ViewPort);

  // the camera moves with the banners as they were, and it follows. off the
  // point the camera orbits, so that it does move on screen
  Mine.Position = Vec3(0.3f, 0.2f, 0.f);
  Indicators.SyncBanners({Mine});
  Indicators.Update({ViewPort});
  const float Was = Plate->Left;
  ViewPort->MoveCameraOrbitingPoint2DMotion(Vec2(0.1f, 0.f), Vec3::Zero());
  Indicators.Update({ViewPort});
  const std::vector<PlacedBanner> Moved = LayOutBanners(
      {Mine}, ViewPort->TakeCameraSnapshot(), Vec3::Zero(), 0.f);
  REQUIRE_EQ(Moved.size(), 1);
  CHECK(Plate->Left == doctest::Approx(Moved[0].Left));
  CHECK_NE(Plate->Left, Was);

  // selected, and then somebody else's, it changes colour
  Mine.SelectedBy = Mine.Owner;
  Indicators.SyncBanners({Mine});
  Indicators.Update({ViewPort});
  const std::string SelectedColour = Plate->Material;
  CHECK_NE(SelectedColour, OwnColour);
  Mine.Owner += 1;
  Indicators.SyncBanners({Mine});
  Indicators.Update({ViewPort});
  CHECK_NE(Plate->Material, OwnColour);
  CHECK_NE(Plate->Material, SelectedColour);

  Indicators.SyncBanners({});
  Indicators.Update({ViewPort});
  CHECK_FALSE(Plate->Visible);
  CheckDrawn(Control, Plate->Name, ViewPort);
}

TEST_CASE("UnitIndicatorController - a banner's caption and its unit's health "
          "bar stay centred on the banner from every angle") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  OverlayController& Control = *RS.GetOverlayController();
  ViewPortController* ViewPort = RS.CreateViewPort();
  ViewPort->RegisterControllingDevice(nullptr, 95);
  ViewPort->SetOrbitDistanceLimits(1.f, 100.f);
  ViewPort->InitOrbitCamera(Vec3::Zero(), 3.f);
  Rml::Context* Context = RS.GetUiContext(ViewPort);
  REQUIRE(Context != nullptr);

  // leaning, as a unit on a globe is, with a caption longer than its plate.
  // its top, where the bar and banner stand, is the point the camera orbits,
  // so it is on screen from every angle however narrow the viewport (the
  // tests before this one may have split the window many ways)
  const Vec3 Up = Vec3(1.f, 1.f, 0.5f).Normalised();
  const Vec3 At = Up * -0.1f;
  const std::string kLong = "SETTLEMENT";
  UnitBanner Banner;
  Banner.Entity = entt::entity{1};
  Banner.Position = At;
  Banner.Up = Up;
  Banner.Lift = 0.1f;
  Banner.Caption = kLong;
  Banner.Owner = ViewPort->GetViewerPlayerId();
  UnitIndicatorEntry Bar(entt::entity{1}, At, Up, 0.5f, 0, Banner.Lift);
  Bar.WorldAnchor = At + Up * Banner.Lift;

  UnitIndicatorController Indicators(&Control, nullptr);
  Indicators.SyncBanners({Banner});
  Indicators.SyncIndicators(SyncUnitIndicatorsEvent({Bar}));

  const auto CentreX = [&Control](const std::string& Name) -> float {
    Rml::Element* Drawn = Control.FindDrawn(Name);
    return Drawn->GetAbsoluteOffset(Rml::BoxArea::Border).x +
           Drawn->GetBox().GetSize(Rml::BoxArea::Border).x * 0.5f;
  };

  for (int Step = 0; Step < 24; ++Step) {
    ViewPort->MoveCameraOrbitingPoint2DMotion(
        Vec2(0.37f, Step % 4 < 2 ? 0.21f : -0.23f), Vec3::Zero());
    Indicators.Update({ViewPort});
    Context->Update();

    const UiElement* Plate = Control.GetModel().Find("UNIT_BANNER_PLATE_95_0");
    REQUIRE(Plate != nullptr);
    REQUIRE(Plate->Visible);
    CAPTURE(Step);
    const float PlateX = CentreX("UNIT_BANNER_PLATE_95_0");
    // within a pixel, as RmlUi rounds the layout to them
    CHECK(std::abs(CentreX("UNIT_BANNER_CAPTION_95_0") - PlateX) <= 1.f);
    REQUIRE(Control.GetModel().Find("UNIT_BAR_TRACK_95_0")->Visible);
    CHECK(std::abs(CentreX("UNIT_BAR_TRACK_95_0") - PlateX) <= 1.f);
    // and the line fits its box, which is when RmlUi centres it
    Rml::Element* Caption = Control.FindDrawn("UNIT_BANNER_CAPTION_95_0");
    CHECK(Rml::ElementUtilities::GetStringWidth(Caption, kLong) <
          Caption->GetBox().GetSize(Rml::BoxArea::Content).x);
  }
}

TEST_CASE("OverlayController - re-placing an element where it already is "
          "leaves RmlUi's copy alone, and a change still reaches it") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  OverlayController& Control = *RS.GetOverlayController();
  ViewPortController* ViewPort = RS.CreateViewPort();
  ViewPort->RegisterControllingDevice(nullptr, 94);
  Control.EnsureOverlay("T994_Overlay", ViewPort);

  UiElement Panel;
  Panel.Name = "T994_Panel";
  Panel.Overlay = "T994_Overlay";
  Panel.Material = "BLACK";
  REQUIRE(Control.AddPanel(Panel));
  UiElement Text;
  Text.Name = "T994_Text";
  Text.Kind = UiElementKind::Text;
  Text.Overlay = "T994_Overlay";
  Text.Parent = Panel.Name;
  REQUIRE(Control.AddCaption(Text));
  Control.SetCaption("T994_Text", "HELLO", 0.02f, "#1A1A1A");

  // the text RmlUi built for the caption is kept, not built again, while the
  // caption stays the same
  Rml::Element* Drawn = Control.FindDrawn("T994_Text");
  REQUIRE(Drawn != nullptr);
  REQUIRE(Drawn->GetNumChildren() == 1);
  const Rml::Element* Words = Drawn->GetChild(0);
  Control.PlaceElement("T994_Text", 0.1f, 0.1f, 0.2f, 0.05f);
  Control.PlaceElement("T994_Text", 0.1f, 0.1f, 0.2f, 0.05f);
  CHECK(Drawn->GetChild(0) == Words);
  CheckDrawn(Control, "T994_Text", ViewPort);

  // changes still go through: a move, new words, a new colour
  Control.PlaceElement("T994_Text", 0.3f, 0.2f, 0.2f, 0.05f);
  CheckDrawn(Control, "T994_Text", ViewPort);
  Control.SetCaption("T994_Text", "WORLD", 0.02f, "#FFFFFF");
  REQUIRE(Drawn->GetNumChildren() == 1);
  CHECK_EQ(Drawn->GetInnerRML(), "WORLD");
  CheckDrawn(Control, "T994_Text", ViewPort);

  // a colour the UI doesn't know is refused, and the caption is kept
  Control.SetCaption("T994_Text", "NOPE", 0.02f, "CRIMSON");
  CHECK_EQ(Control.GetModel().Find("T994_Text")->Caption, "WORLD");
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
  CHECK_NE(Control.FindDrawn(Track->Name)->GetContext(),
           RS.GetSharedUiContext());

  // a pool of tracks and one of banner plates, made once. the overlay isn't
  // a player's UI_Overlay_, so no hit test visits it and a press never lands
  // on a bar
  CHECK_EQ(Overlay->Elements.size(), 32 + kMaxBanners);

  Bars.SyncIndicators(SyncUnitIndicatorsEvent({}));
  Bars.Update({ViewPort});
  CHECK_FALSE(Track->Visible);
  CheckDrawn(Control, Track->Name, ViewPort);
}

TEST_CASE("UnitIndicatorController - banners and bars draw under the "
          "player's UI, though made after it and pulled to the front") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  OverlayController& Control = *RS.GetOverlayController();
  ViewPortController* ViewPort = RS.CreateViewPort();
  ViewPort->RegisterControllingDevice(nullptr, 98);
  ViewPort->SetOrbitDistanceLimits(1.f, 100.f);
  ViewPort->InitOrbitCamera(Vec3::Zero(), 5.f);

  // the UI first, with a backdrop drawn behind the rest of it as a popup's is
  Control.CreateOverlay(CreateOverlayEvent("T998_ui", nullptr, ViewPort));
  Control.AddBox(OverlayAddBoxEvent({0.4f, 0.4f}, {0.2f, 0.2f}, "T998_box",
                                    "#404040", "T998_ui", true, -100));

  UnitIndicatorController Bars(&Control, nullptr);
  UnitIndicatorEntry Hurt(entt::entity{1}, Vec3{0.f, 0.f, 0.f},
                          Vec3{0.f, 1.f, 0.f}, 0.5f, 0);
  Hurt.WorldAnchor = Vec3{0.f, 0.f, 0.f};
  Bars.SyncIndicators(SyncUnitIndicatorsEvent({Hurt}));
  Bars.Update({ViewPort});

  CHECK_EQ(Control.GetModel().FindOverlay("UNIT_INDICATOR_OVERLAY_98")->Layer,
           UiOverlay::kWorldLayer);
  Rml::ElementDocument* Ui = Control.FindDrawn("T998_box")->GetOwnerDocument();
  Rml::ElementDocument* World =
      Control.FindDrawn("UNIT_BAR_TRACK_98_0")->GetOwnerDocument();
  REQUIRE_NE(Ui, World);
  REQUIRE_EQ(Ui->GetContext(), World->GetContext());
  // as a click focusing it would
  World->PullToFront();
  Ui->GetContext()->Update();
  // the backdrop's -100 only orders it within its own document, which
  // stacks as a whole over the banners'
  CHECK_LT(World->GetZIndex(), Ui->GetZIndex());
}

TEST_CASE("OverlayController - fits in a batch wait for its end, and come "
          "to what they do one at a time") {
  OverlayController& Control = Controller();
  const std::string Overlay = "T948_Overlay";
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  FitButton(Control, Overlay, "T948_Alone", "Play Game", 0.01f, 0.005f);
  const UiElement* Alone = Control.GetModel().Find("T948_Alone");
  const float Expect = Alone->Width;
  REQUIRE_GT(Expect, 0.f);

  Control.BeginBatch();
  FitButton(Control, Overlay, "T948_Batched", "Play Game", 0.01f, 0.005f);
  FitButton(Control, Overlay, "T948_Short", "Play", 0.01f, 0.005f);
  const UiElement* Batched = Control.GetModel().Find("T948_Batched");
  const UiElement* Short = Control.GetModel().Find("T948_Short");
  CHECK_EQ(Batched->Width, 0.f);  // not fitted yet
  Control.EndBatch();
  CHECK_EQ(Batched->Width, Expect);
  CHECK_EQ(Batched->Height, Alone->Height);
  CHECK_GT(Short->Width, 0.f);
  CHECK_LT(Short->Width, Batched->Width);
}
