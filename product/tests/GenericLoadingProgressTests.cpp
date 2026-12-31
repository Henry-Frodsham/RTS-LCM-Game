// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <RmlUi/Core.h>

#include <vector>

#include "engine/core/EventBus.h"
#include "engine/ui/GenericButton.h"
#include "engine/ui/GenericLoadingProgress.h"
#include "engine/ui/OverlayController.h"
#include "engine/ui/UiStyle.h"
#include "engine/render/RenderSystem.h"

TEST_CASE("GenericLoadingProgress - construction does not throw") {
  RenderSystem::GetInstance().Init();
  CHECK_NOTHROW(GenericLoadingProgress(
      "test_bar", std::vector<float>{0.1f, 0.1f},
      std::vector<float>{0.3f, 0.03f}, nullptr, 121));
}

TEST_CASE("GenericLoadingProgress - ChangeVisibility does not throw") {
  RenderSystem::GetInstance().Init();
  GenericLoadingProgress Obj("vis_bar", std::vector<float>{0.1f, 0.1f},
                             std::vector<float>{0.3f, 0.03f}, nullptr, 122);
  CHECK_NOTHROW(Obj.ChangeVisibility(false));
  CHECK_NOTHROW(Obj.ChangeVisibility(true));
}

TEST_CASE("GenericLoadingProgress - MaintainScaling does not throw") {
  RenderSystem::GetInstance().Init();
  GenericLoadingProgress Obj("scale_bar", std::vector<float>{0.2f, 0.2f},
                             std::vector<float>{0.3f, 0.03f}, nullptr, 123);
  CHECK_NOTHROW(Obj.MaintainScaling());
}

TEST_CASE("GenericLoadingProgress - SetProgress within [0,1] is kept") {
  RenderSystem::GetInstance().Init();
  GenericLoadingProgress Obj("range_bar", std::vector<float>{0.2f, 0.2f},
                             std::vector<float>{0.3f, 0.03f}, nullptr, 124);
  Obj.SetProgress(0.f);
  CHECK(Obj.GetProgress() == doctest::Approx(0.f));

  Obj.SetProgress(0.5f);
  CHECK(Obj.GetProgress() == doctest::Approx(0.5f));

  Obj.SetProgress(1.f);
  CHECK(Obj.GetProgress() == doctest::Approx(1.f));
}

TEST_CASE("GenericLoadingProgress - SetProgress above 1 is clamped") {
  RenderSystem::GetInstance().Init();
  GenericLoadingProgress Obj("over_bar", std::vector<float>{0.2f, 0.2f},
                             std::vector<float>{0.3f, 0.03f}, nullptr, 125);
  Obj.SetProgress(5.f);
  CHECK(Obj.GetProgress() == doctest::Approx(1.f));
  CHECK_NOTHROW(Obj.MaintainScaling());
}

TEST_CASE("GenericLoadingProgress - SetProgress below 0 is clamped") {
  RenderSystem::GetInstance().Init();
  GenericLoadingProgress Obj("under_bar", std::vector<float>{0.2f, 0.2f},
                             std::vector<float>{0.3f, 0.03f}, nullptr, 126);
  Obj.SetProgress(-5.f);
  CHECK(Obj.GetProgress() == doctest::Approx(0.f));
  CHECK_NOTHROW(Obj.MaintainScaling());
}

TEST_CASE("GenericLoadingProgress - undersized position and dimension vectors "
         "are rejected rather than indexed") {
  RenderSystem::GetInstance().Init();
  CHECK_NOTHROW(GenericLoadingProgress(
      "short_bar", std::vector<float>{}, std::vector<float>{0.3f}, nullptr,
      127));
}

// the loading screen sets the progress every frame, and maintains the bar
// every frame, so only a change of progress is sent to the render side
TEST_CASE("GenericLoadingProgress - only a change of progress is sent") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  GenericLoadingProgress Obj("quiet_bar", std::vector<float>{0.2f, 0.2f},
                             std::vector<float>{0.3f, 0.03f}, nullptr, 127);
  RS.RenderQueue->Reset();
  EventBus Counter;
  int Edits = 0;
  Counter.Subscribe<OverlayEditPanelEvent>(
      [&](const OverlayEditPanelEvent&) { ++Edits; });

  // it starts empty, so nothing, then a move, then the same again, then
  // two out of range values that clamp to the same end
  Obj.SetProgress(0.f);
  Obj.MaintainScaling();
  RS.RenderQueue->Dispatch(Counter);
  CHECK_EQ(Edits, 0);
  Obj.SetProgress(0.4f);
  Obj.SetProgress(0.4f);
  RS.RenderQueue->Dispatch(Counter);
  CHECK_EQ(Edits, 1);
  Obj.SetProgress(2.f);
  Obj.SetProgress(3.f);
  RS.RenderQueue->Dispatch(Counter);
  CHECK_EQ(Edits, 2);
  CHECK(Obj.GetProgress() == doctest::Approx(1.f));
}

TEST_CASE("GenericLoadingProgress - drawn as a button is, its fill kept "
          "inside the border even when full") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Reset();
  GenericLoadingProgress Obj("styled_bar", std::vector<float>{0.2f, 0.4f},
                             std::vector<float>{0.5f, 0.04f}, nullptr, 128);
  Obj.SetProgress(1.f);
  RS.RenderQueue->Dispatch();

  const OverlayController& Control = *RS.GetOverlayController();
  const UiElement* Track = Control.GetModel().Find("styled_bar_128");
  const UiElement* Fill = Control.GetModel().Find("styled_bar_fill_128");
  REQUIRE(Track != nullptr);
  REQUIRE(Fill != nullptr);
  CHECK(Track->Bordered);
  CHECK_EQ(Track->Material, UiStyle::Game().ProgressBackdropColour);
  CHECK_EQ(Fill->Material, UiStyle::Game().ProgressFillColour);
  CHECK(Fill->Width == doctest::Approx(0.5f));

  Rml::Element* TrackDrawn = Control.FindDrawn("styled_bar_128");
  Rml::Element* FillDrawn = Control.FindDrawn("styled_bar_fill_128");
  REQUIRE(TrackDrawn != nullptr);
  REQUIRE(FillDrawn != nullptr);
  TrackDrawn->GetContext()->Update();
  const float Border =
      TrackDrawn->GetBox().GetEdge(Rml::BoxArea::Border, Rml::BoxEdge::Left);
  REQUIRE_GT(Border, 0.f);

  // the fill is drawn inside the track's border, however full it is
  const Rml::Vector2f Inside =
      TrackDrawn->GetAbsoluteOffset(Rml::BoxArea::Padding);
  const Rml::Vector2f InsideSize =
      TrackDrawn->GetBox().GetSize(Rml::BoxArea::Padding);
  const Rml::Vector2f FillAt =
      FillDrawn->GetAbsoluteOffset(Rml::BoxArea::Border);
  const Rml::Vector2f FillSize =
      FillDrawn->GetBox().GetSize(Rml::BoxArea::Border);
  CHECK(FillAt.x == doctest::Approx(Inside.x));
  CHECK(FillAt.y == doctest::Approx(Inside.y));
  CHECK(FillSize.x == doctest::Approx(InsideSize.x));
  CHECK(FillSize.y == doctest::Approx(InsideSize.y));

  // and half full is about half of it
  Obj.SetProgress(0.5f);
  RS.RenderQueue->Dispatch();
  TrackDrawn->GetContext()->Update();
  const float Half = FillDrawn->GetBox().GetSize(Rml::BoxArea::Border).x;
  CHECK_GT(Half, InsideSize.x * 0.45f);
  CHECK_LT(Half, InsideSize.x * 0.55f);

  // a button's caption is still placed from its outer edge
  GenericButton Button("unclipped_button", "Ready",
                       std::vector<float>{0.5f, 0.2f}, nullptr,
                       [](EventQueue&, float, float) {}, nullptr, 128);
  RS.RenderQueue->Dispatch();
  Rml::Element* ButtonDrawn = Control.FindDrawn("unclipped_button_128");
  REQUIRE(ButtonDrawn != nullptr);
  Rml::Element* Caption = Control.FindDrawn("unclipped_button_text_128");
  REQUIRE(Caption != nullptr);
  ButtonDrawn->GetContext()->Update();
  CHECK_LT(Caption->GetBox().GetEdge(Rml::BoxArea::Margin, Rml::BoxEdge::Left),
           0.f);
  RS.RenderQueue->Reset();
}
