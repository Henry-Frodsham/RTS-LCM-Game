// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <RmlUi/Core.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "engine/core/PerfZones.h"
#include "engine/input/InputCommand.h"
#include "engine/render/RenderSystem.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/OverlayController.h"
#include "engine/ui/UIGroupedBoundBox.h"
#include "engine/ui/UiStyle.h"

// a grouped bound box is a panel the render side keeps round its members,
// with twice a button's padding clear, behind them, and a level deeper (and
// further back, in the next colour) for each group it encloses

namespace {
OverlayController& Controller() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  return *RS.GetOverlayController();
}

// a group's padding, which is in viewport heights, as widths and as heights
float PadX(const OverlayController& Control, const std::string& Name) {
  const Rml::Element* Drawn = Control.FindDrawn(Name);
  REQUIRE(Drawn != nullptr);
  const Rml::Vector2i Size = Drawn->GetContext()->GetDimensions();
  return 2.f * UiStyle::Game().ButtonPaddingX * static_cast<float>(Size.y) /
         static_cast<float>(Size.x);
}
// the same each way: twice a button's side padding, in viewport heights
float PadY() { return 2.f * UiStyle::Game().ButtonPaddingX; }

// the layer RmlUi draws Name on, once its styles are computed
float ZIndex(const OverlayController& Control, const std::string& Name) {
  Rml::Element* Drawn = Control.FindDrawn(Name);
  REQUIRE(Drawn != nullptr);
  Drawn->GetContext()->Update();
  CAPTURE(Name);
  return Drawn->GetZIndex();
}

UiBox BoxOf(const OverlayController& Control, const std::string& Name) {
  return Control.GetModel().DerivedBox(Name);
}

// Outer encloses Inner with at least a padding clear on every side, so the
// two edges never meet
void CheckClear(const OverlayController& Control, const std::string& Outer,
                const std::string& Inner) {
  CAPTURE(Outer);
  CAPTURE(Inner);
  const UiBox O = BoxOf(Control, Outer);
  const UiBox I = BoxOf(Control, Inner);
  const float X = PadX(Control, Outer) * 0.999f;
  const float Y = PadY() * 0.999f;
  CHECK_LE(O.Left + X, I.Left);
  CHECK_LE(O.Top + Y, I.Top);
  CHECK_GE(O.Left + O.Width - X, I.Left + I.Width);
  CHECK_GE(O.Top + O.Height - Y, I.Top + I.Height);
}

void AddButton(OverlayController& Control, const std::string& Overlay,
               const std::string& Name, float Left, float Top) {
  Control.AddBox(OverlayAddBoxEvent({Left, Top}, {0.1f, 0.05f}, Name,
                                    UiStyle::Game().ButtonColour, Overlay,
                                    true));
}
}  // namespace

TEST_CASE("UIGroupedBoundBox - a group encloses its members with twice a "
          "button's padding, drawn behind them in the first group colour") {
  OverlayController& Control = Controller();
  const std::string Overlay = "T940_Overlay";
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  AddButton(Control, Overlay, "T940_A", 0.1f, 0.1f);
  AddButton(Control, Overlay, "T940_B", 0.3f, 0.2f);

  Control.GroupElements(
      OverlayGroupEvent("T940_Group", Overlay, {"T940_A", "T940_B"}));

  const UiElement* Group = Control.GetModel().Find("T940_Group");
  REQUIRE(Group != nullptr);
  CHECK(Group->Visible);
  CHECK(Group->Bordered);
  CHECK_EQ(Group->Material, UiStyle::Game().GroupColour(0));
  CHECK_EQ(Group->Layer, -1);

  // exactly round the two, from A's top left to B's bottom right
  const float X = PadX(Control, "T940_Group");
  CHECK(Group->Left == doctest::Approx(0.1f - X));
  CHECK(Group->Top == doctest::Approx(0.1f - PadY()));
  CHECK(Group->Width == doctest::Approx(0.3f + 2.f * X));
  CHECK(Group->Height == doctest::Approx(0.15f + 2.f * PadY()));
  CheckClear(Control, "T940_Group", "T940_A");
  CheckClear(Control, "T940_Group", "T940_B");

  // RmlUi draws it below the buttons, which are on no layer of their own
  const Rml::Element* Drawn = Control.FindDrawn("T940_Group");
  REQUIRE(Drawn != nullptr);
  CHECK_LT(ZIndex(Control, "T940_Group"), ZIndex(Control, "T940_A"));

  // nothing happens pressing it where no member is
  CHECK_NOTHROW(Control.OverlayPressedCheck(PressActionCommand(
      ActionContext(0.25f, 0.12f, true, 940, nullptr), false)));
  CHECK_EQ(Group->Material, UiStyle::Game().GroupColour(0));
}

TEST_CASE("UIGroupedBoundBox - a group of groups is a level deeper: "
          "further back, the next colour, and never touching them") {
  OverlayController& Control = Controller();
  const std::string Overlay = "T942_Overlay";
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  AddButton(Control, Overlay, "T942_A", 0.1f, 0.1f);
  AddButton(Control, Overlay, "T942_B", 0.1f, 0.3f);
  AddButton(Control, Overlay, "T942_C", 0.5f, 0.1f);

  Control.GroupElements(
      OverlayGroupEvent("T942_Pair", Overlay, {"T942_A", "T942_B"}));
  Control.GroupElements(OverlayGroupEvent("T942_Single", Overlay,
                                          {"T942_C"}));
  Control.GroupElements(OverlayGroupEvent("T942_Page", Overlay,
                                          {"T942_Pair", "T942_Single"}));
  // a group of a level 1 group and a loose button is as deep as its deepest
  Control.GroupElements(
      OverlayGroupEvent("T942_All", Overlay, {"T942_A", "T942_Page"}));

  const OverlayModel& Model = Control.GetModel();
  CHECK_EQ(Model.Find("T942_Pair")->Material, UiStyle::Game().GroupColour(0));
  CHECK_EQ(Model.Find("T942_Page")->Material, UiStyle::Game().GroupColour(1));
  CHECK_EQ(Model.Find("T942_All")->Material, UiStyle::Game().GroupColour(2));
  CHECK_EQ(Model.Find("T942_Pair")->Layer, -1);
  CHECK_EQ(Model.Find("T942_Page")->Layer, -2);
  CHECK_EQ(Model.Find("T942_All")->Layer, -3);
  CHECK_LT(ZIndex(Control, "T942_Page"), ZIndex(Control, "T942_Pair"));

  CheckClear(Control, "T942_Page", "T942_Pair");
  CheckClear(Control, "T942_Page", "T942_Single");
  CheckClear(Control, "T942_All", "T942_Page");
  // the page is exactly a padding round the groups inside it
  const UiBox Page = BoxOf(Control, "T942_Page");
  const UiBox Pair = BoxOf(Control, "T942_Pair");
  CHECK(Page.Left == doctest::Approx(Pair.Left - PadX(Control, "T942_Page")));
  CHECK(Page.Top == doctest::Approx(Pair.Top - PadY()));

  // moving a button moves every level round it
  Control.EditPanel(OverlayEditPanelEvent("T942_C", Overlay, {-1.f, -1.f},
                                          {0.6f, 0.5f}));
  CheckClear(Control, "T942_Single", "T942_C");
  CheckClear(Control, "T942_Page", "T942_Single");
  CheckClear(Control, "T942_All", "T942_Page");
  CHECK(BoxOf(Control, "T942_Page").Top + BoxOf(Control, "T942_Page").Height ==
        doctest::Approx(0.55f + 2.f * PadY()));
}

TEST_CASE("UIGroupedBoundBox - a group follows its members as they are "
          "shown and hidden, and hides while none of them shows") {
  OverlayController& Control = Controller();
  const std::string Overlay = "T943_Overlay";
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  AddButton(Control, Overlay, "T943_A", 0.1f, 0.1f);
  AddButton(Control, Overlay, "T943_B", 0.5f, 0.5f);
  Control.GroupElements(
      OverlayGroupEvent("T943_Group", Overlay, {"T943_A", "T943_B"}));
  const UiElement* Group = Control.GetModel().Find("T943_Group");
  REQUIRE(Group != nullptr);
  const float FullWidth = Group->Width;

  Control.ChangeOverlayVisibility(
      ChangeOverlayVisibilityEvent(Overlay, "T943_B", false));
  CHECK(Group->Visible);
  CHECK(Group->Width == doctest::Approx(0.1f + 2.f * PadX(Control,
                                                         "T943_Group")));
  CHECK_LT(Group->Width, FullWidth);

  Control.ChangeOverlayVisibility(
      ChangeOverlayVisibilityEvent(Overlay, "T943_A", false));
  CHECK_FALSE(Group->Visible);

  Control.ChangeOverlayVisibility(
      ChangeOverlayVisibilityEvent(Overlay, "T943_A", true));
  CHECK(Group->Visible);

  // hidden itself, it stays hidden whatever its members do, and is fitted
  // round them as they are now once it is shown
  Control.ChangeOverlayVisibility(
      ChangeOverlayVisibilityEvent(Overlay, "T943_Group", false));
  Control.ChangeOverlayVisibility(
      ChangeOverlayVisibilityEvent(Overlay, "T943_B", true));
  CHECK_FALSE(Group->Visible);
  Control.ChangeOverlayVisibility(
      ChangeOverlayVisibilityEvent(Overlay, "T943_Group", true));
  CHECK(Group->Visible);
  CHECK(Group->Width == doctest::Approx(FullWidth));

  const Rml::Element* Drawn = Control.FindDrawn("T943_Group");
  REQUIRE(Drawn != nullptr);
  CHECK(Drawn->IsVisible());
}

TEST_CASE("UIGroupedBoundBox - what is inside a member is enclosed as it is "
          "drawn, a label above its track and a caption past its box") {
  OverlayController& Control = Controller();
  const std::string Overlay = "T944_Overlay";
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  // a slider's track with its label lifted above it, and a caption far too
  // long for the box it was given
  Control.AddBox(OverlayAddBoxEvent({0.2f, 0.4f}, {0.1f, 0.03f}, "T944_Track",
                                    "BLACK", Overlay));
  Control.AddTextToPanel(OverlayAddTextToPanelEvent(
      "T944_Track", "T944_Label", "A label much longer than its track",
      "WHITE", {0.f, -0.033f}, {0.1f, 0.03f}));
  Control.GroupElements(OverlayGroupEvent("T944_Group", Overlay,
                                          {"T944_Track"}));

  const UiElement* Group = Control.GetModel().Find("T944_Group");
  REQUIRE(Group != nullptr);
  CHECK(Group->Top == doctest::Approx(0.4f - 0.033f - PadY()));
  CHECK(Group->Top + Group->Height == doctest::Approx(0.43f + PadY()));
  // wider than the track, round the caption as laid out
  CHECK_GT(Group->Width, 0.1f + 2.f * PadX(Control, "T944_Group"));
}

TEST_CASE("UIGroupedBoundBox - a member that isn't in the group's overlay "
          "is left out, and a group that can't be made is not") {
  OverlayController& Control = Controller();
  const std::string Overlay = "T945_Overlay";
  const std::string Other = "T945_Other";
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  Control.CreateOverlay(CreateOverlayEvent(Other));
  AddButton(Control, Overlay, "T945_A", 0.1f, 0.1f);
  AddButton(Control, Other, "T945_Elsewhere", 0.6f, 0.6f);

  Control.GroupElements(OverlayGroupEvent(
      "T945_Group", Overlay, {"T945_Missing", "T945_A", "T945_Elsewhere"}));
  const UiElement* Group = Control.GetModel().Find("T945_Group");
  REQUIRE(Group != nullptr);
  CHECK(Group->Width == doctest::Approx(0.1f + 2.f * PadX(Control,
                                                         "T945_Group")));
  CHECK_EQ(Group->Layer, -1);

  // no member at all is a group with nothing to show
  Control.GroupElements(OverlayGroupEvent("T945_Empty", Overlay, {}));
  REQUIRE(Control.GetModel().Find("T945_Empty") != nullptr);
  CHECK_FALSE(Control.GetModel().Find("T945_Empty")->Visible);

  // an overlay that doesn't exist, and a name that is taken
  Control.GroupElements(
      OverlayGroupEvent("T945_Lost", "T945_Nowhere", {"T945_A"}));
  CHECK(Control.GetModel().Find("T945_Lost") == nullptr);
  Control.GroupElements(OverlayGroupEvent("T945_A", Overlay, {"T945_A"}));
  CHECK_EQ(Control.GetModel().Find("T945_A")->Layer, 0);
  CHECK_EQ(Control.GetModel().Find("T945_A")->Material,
           UiStyle::Game().ButtonColour);
}

TEST_CASE("UIGroupedBoundBox - built from elements on the game thread, it "
          "is fitted round their buttons once the render side has them") {
  OverlayController& Control = Controller();
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Reset();
  const int Thread = 946;
  auto NoPress = [](EventQueue&, float, float) {};
  GenericButton A("T946_a", "Play", {0.3f, 0.3f}, nullptr, NoPress, nullptr,
                  Thread);
  GenericButton B("T946_b", "Options", {0.3f, 0.4f}, nullptr, NoPress,
                  nullptr, Thread);
  // a null member is skipped
  UIGroupedBoundBox Pair("T946_pair", {&A, &B, nullptr}, Thread);
  UIGroupedBoundBox Page("T946_page", {&Pair}, Thread);
  CHECK(Pair.BoundedNames() == std::vector<std::string>{"T946_pair_946"});
  RS.RenderQueue->Dispatch();

  const OverlayModel& Model = Control.GetModel();
  const UiElement* PairBox = Model.Find("T946_pair_946");
  const UiElement* PageBox = Model.Find("T946_page_946");
  REQUIRE(PairBox != nullptr);
  REQUIRE(PageBox != nullptr);
  CHECK_EQ(PairBox->Overlay, "UI_Overlay_946");
  CHECK_EQ(PageBox->Material, UiStyle::Game().GroupColour(1));
  CHECK(PairBox->Visible);
  CheckClear(Control, "T946_pair_946", "T946_a_946");
  CheckClear(Control, "T946_pair_946", "T946_b_946");
  CheckClear(Control, "T946_page_946", "T946_pair_946");

  // a new caption refits the button, and the groups round it
  const float Before = PairBox->Width;
  A.SetText("A caption a good deal longer than Options");
  RS.RenderQueue->Dispatch();
  CHECK_GT(PairBox->Width, Before);
  CheckClear(Control, "T946_pair_946", "T946_a_946");
  CheckClear(Control, "T946_page_946", "T946_pair_946");

  Page.ChangeVisibility(false);
  RS.RenderQueue->Dispatch();
  CHECK_FALSE(PageBox->Visible);
  CHECK(PairBox->Visible);
  RS.RenderQueue->Reset();
}

TEST_CASE("UIGroupedBoundBox - a raised group is drawn over a window's "
          "layers, and still behind its members") {
  OverlayController& Control = Controller();
  const std::string Overlay = "T941_Overlay";
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  AddButton(Control, Overlay, "T941_A", 0.1f, 0.1f);
  constexpr int kRaise = 1000000;
  Control.GroupElements(
      OverlayGroupEvent("T941_Group", Overlay, {"T941_A"}, kRaise));
  CHECK_EQ(Control.GetModel().Find("T941_Group")->Layer, kRaise - 1);
  CHECK_GT(Control.GetModel().Find("T941_Group")->Layer,
           OverlayWindowEvent::kLayersPerDepth * 10);
}

TEST_CASE("UIGroupedBoundBox - events in a batch fit their groups once, at "
          "the end, to what they come to one at a time") {
  OverlayController& Control = Controller();
  const std::string Overlay = "T947_Overlay";
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  AddButton(Control, Overlay, "T947_A", 0.1f, 0.1f);
  AddButton(Control, Overlay, "T947_B", 0.5f, 0.5f);
  Control.GroupElements(
      OverlayGroupEvent("T947_Group", Overlay, {"T947_A", "T947_B"}));
  const UiElement* Group = Control.GetModel().Find("T947_Group");
  REQUIRE(Group != nullptr);
  const float FullWidth = Group->Width;

  Control.BeginBatch();
  Control.ChangeOverlayVisibility(
      ChangeOverlayVisibilityEvent(Overlay, "T947_B", false));
  // nothing is fitted until the batch ends
  CHECK(Group->Width == doctest::Approx(FullWidth));
  Control.ChangeOverlayVisibility(
      ChangeOverlayVisibilityEvent(Overlay, "T947_A", false));
  Control.ChangeOverlayVisibility(
      ChangeOverlayVisibilityEvent(Overlay, "T947_A", true));
  Control.EndBatch();
  CHECK(Group->Visible);
  CHECK(Group->Width == doctest::Approx(0.1f + 2.f * PadX(Control,
                                                         "T947_Group")));

  // and after it, events are fitted at once again
  Control.ChangeOverlayVisibility(
      ChangeOverlayVisibilityEvent(Overlay, "T947_A", false));
  CHECK_FALSE(Group->Visible);

  // an empty batch changes nothing
  Control.BeginBatch();
  Control.EndBatch();
  CHECK_FALSE(Group->Visible);
}

namespace {
// how many elements Change has drawn again
int64_t Redrawn(const std::function<void()>& Change) {
  perf::TakeSamples();
  perf::SetRecording(true);
  Change();
  perf::SetRecording(false);
  for (const PerfSample& Sample : perf::TakeSamples()) {
    if (Sample.Name == "uimirror/Sync") return Sample.Calls;
  }
  return 0;
}
}  // namespace

TEST_CASE("OverlayController - told what it already shows, it draws nothing "
          "again, and draws what does change") {
  OverlayController& Control = Controller();
  const std::string Overlay = "T949_Overlay";
  Control.CreateOverlay(CreateOverlayEvent(Overlay));
  AddButton(Control, Overlay, "T949_A", 0.1f, 0.1f);
  AddButton(Control, Overlay, "T949_B", 0.3f, 0.2f);
  UiElement Caption;
  Caption.Name = "T949_Text";
  Caption.Kind = UiElementKind::Text;
  Caption.Overlay = Overlay;
  Caption.Caption = "100";
  REQUIRE(Control.AddCaption(Caption));
  Control.GroupElements(
      OverlayGroupEvent("T949_Group", Overlay, {"T949_A", "T949_B"}));

  const auto Write = [&](const std::string& Text) {
    return Redrawn([&]() {
      Control.EditText(OverlayEditTextEvent("T949_Text", Overlay, {-1.f, -1.f},
                                            {-1.f, -1.f}, "USE_OLD", Text));
    });
  };
  const auto Show = [&](const std::string& Name, bool Shown) {
    return Redrawn([&]() {
      Control.ChangeOverlayVisibility(
          ChangeOverlayVisibilityEvent(Overlay, Name, Shown));
    });
  };
  const UiElement* Group = Control.GetModel().Find("T949_Group");
  const float Wide = Group->Width;

  CHECK_EQ(Write("100"), 0);
  CHECK_EQ(Show("T949_B", true), 0);

  CHECK_GT(Write("200"), 0);
  CHECK_EQ(Control.GetModel().Find("T949_Text")->Caption, "200");

  // the group still follows a member that goes and comes back
  CHECK_GT(Show("T949_B", false), 0);
  CHECK_LT(Group->Width, Wide);
  CHECK_EQ(Show("T949_B", false), 0);
  CHECK_GT(Show("T949_B", true), 0);
  CHECK(Group->Width == doctest::Approx(Wide));

  // the same fit of the same caption is made once
  const auto Fit = [&](float X) {
    return Redrawn([&]() {
      Control.FitPanelToText(OverlayFitPanelToTextEvent(
          "T949_A", "T949_Text", Overlay, {X, 0.12f}, {0.01f, 0.01f}));
    });
  };
  CHECK_GT(Fit(0.2f), 0);
  CHECK_EQ(Fit(0.2f), 0);
  CHECK_GT(Fit(0.25f), 0);
  Write("20000");
  CHECK_GT(Fit(0.25f), 0);

  // told to show again while it has no member to go round, it stays hidden,
  // and is back with the member
  Show("T949_A", false);
  Show("T949_B", false);
  CHECK_FALSE(Group->Visible);
  CHECK_EQ(Show("T949_Group", true), 0);
  CHECK_FALSE(Group->Visible);
  Show("T949_A", true);
  CHECK(Group->Visible);
}
