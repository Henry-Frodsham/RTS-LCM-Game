// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/input/InputCommand.h"
#include "engine/render/RenderSystem.h"
#include "engine/ui/GenericSlider.h"
#include "engine/ui/OverlayController.h"

TEST_CASE("GenericSlider - construction does not throw") {
  RenderSystem::GetInstance().Init();
  CHECK_NOTHROW(GenericSlider(
      "test_slider", "test", std::vector<float>{0.1f, 0.1f},
      std::vector<float>{0.2f, 0.03f}, 0.f, 1.f, nullptr,
      [](EventQueue&, float) {}, nullptr, 111));
}

TEST_CASE("GenericSlider - ChangeVisibility does not throw") {
  RenderSystem::GetInstance().Init();
  GenericSlider Obj("vis_slider", "test", std::vector<float>{0.1f, 0.1f},
                    std::vector<float>{0.2f, 0.03f}, 0.f, 1.f, nullptr,
                    [](EventQueue&, float) {}, nullptr, 112);
  CHECK_NOTHROW(Obj.ChangeVisibility(false));
  CHECK_NOTHROW(Obj.ChangeVisibility(true));
}

TEST_CASE("GenericSlider - MaintainScaling does not throw") {
  RenderSystem::GetInstance().Init();
  GenericSlider Obj("scale_slider", "test", std::vector<float>{0.2f, 0.2f},
                    std::vector<float>{0.2f, 0.03f}, 0.f, 1.f, nullptr,
                    [](EventQueue&, float) {}, nullptr, 113);
  CHECK_NOTHROW(Obj.MaintainScaling());
}

TEST_CASE("GenericSlider - repeated MaintainScaling calls after visibility "
         "toggles do not throw") {
  RenderSystem::GetInstance().Init();
  GenericSlider Obj("combo_slider", "test", std::vector<float>{0.3f, 0.3f},
                    std::vector<float>{0.2f, 0.03f}, 0.f, 1.f, nullptr,
                    [](EventQueue&, float) {}, nullptr, 114);
  Obj.ChangeVisibility(false);
  CHECK_NOTHROW(Obj.MaintainScaling());
  Obj.ChangeVisibility(true);
  CHECK_NOTHROW(Obj.MaintainScaling());
}

TEST_CASE("GenericSlider - SetValue maps onto the configured range") {
  RenderSystem::GetInstance().Init();
  GenericSlider Obj("value_slider", "test", std::vector<float>{0.2f, 0.2f},
                    std::vector<float>{0.4f, 0.03f}, 0.f, 100.f, nullptr,
                    [](EventQueue&, float) {}, nullptr, 115);

  CHECK(Obj.GetValue() == doctest::Approx(0.f));

  Obj.SetValue(50.f);
  CHECK(Obj.GetValue() == doctest::Approx(50.f));

  Obj.SetValue(100.f);
  CHECK(Obj.GetValue() == doctest::Approx(100.f));
}

TEST_CASE("GenericSlider - SetValue clamps outside the configured range") {
  RenderSystem::GetInstance().Init();
  GenericSlider Obj("clamp_slider", "test", std::vector<float>{0.2f, 0.2f},
                    std::vector<float>{0.4f, 0.03f}, 0.f, 100.f, nullptr,
                    [](EventQueue&, float) {}, nullptr, 116);

  Obj.SetValue(1000.f);
  CHECK(Obj.GetValue() == doctest::Approx(100.f));

  Obj.SetValue(-1000.f);
  CHECK(Obj.GetValue() == doctest::Approx(0.f));
}

TEST_CASE("GenericSlider - an empty range never divides by zero") {
  RenderSystem::GetInstance().Init();
  GenericSlider Obj("zero_slider", "test", std::vector<float>{0.2f, 0.2f},
                    std::vector<float>{0.4f, 0.03f}, 0.f, 0.f, nullptr,
                    [](EventQueue&, float) {}, nullptr, 117);

  CHECK_NOTHROW(Obj.SetValue(10.f));
  CHECK(Obj.GetValue() == doctest::Approx(0.f));
}

TEST_CASE("GenericSlider - a range that does not start at zero maps onto its "
         "own floor and ceiling") {
  RenderSystem::GetInstance().Init();
  GenericSlider Obj("floor_slider", "test", std::vector<float>{0.2f, 0.2f},
                    std::vector<float>{0.4f, 0.03f}, 640.f, 3840.f, nullptr,
                    [](EventQueue&, float) {}, nullptr, 119);

  // an untouched slider sits at the floor of its range, not at zero
  CHECK(Obj.GetValue() == doctest::Approx(640.f));

  Obj.SetValue(2240.f);
  CHECK(Obj.GetValue() == doctest::Approx(2240.f));

  // and the floor is a floor - it cannot be dragged or set below
  Obj.SetValue(0.f);
  CHECK(Obj.GetValue() == doctest::Approx(640.f));

  Obj.SetValue(10000.f);
  CHECK(Obj.GetValue() == doctest::Approx(3840.f));
}

TEST_CASE("GenericSlider - SetLabelText does not throw") {
  RenderSystem::GetInstance().Init();
  GenericSlider Obj("label_slider", "test", std::vector<float>{0.2f, 0.2f},
                    std::vector<float>{0.4f, 0.03f}, 0.f, 100.f, nullptr,
                    [](EventQueue&, float) {}, nullptr, 120);

  CHECK_NOTHROW(Obj.SetLabelText("test: 50"));
}

TEST_CASE("GenericSlider - undersized position and dimension vectors are "
         "rejected rather than indexed") {
  RenderSystem::GetInstance().Init();
  CHECK_NOTHROW(GenericSlider(
      "short_slider", "test", std::vector<float>{}, std::vector<float>{0.4f},
      0.f, 1.f, nullptr, [](EventQueue&, float) {}, nullptr, 118));
}

// it is called every frame, and every edit makes the render side lay the UI
// out again, so with nothing changed it must send nothing
TEST_CASE("GenericSlider - MaintainScaling sends the render side nothing") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  GenericSlider Obj("quiet_slider", "test", std::vector<float>{0.2f, 0.2f},
                    std::vector<float>{0.2f, 0.03f}, 0.f, 1.f, nullptr,
                    [](EventQueue&, float) {}, nullptr, 115);
  RS.RenderQueue->Reset();
  EventBus Counter;
  int Edits = 0;
  Counter.Subscribe<OverlayEditPanelEvent>(
      [&](const OverlayEditPanelEvent&) { ++Edits; });
  Obj.MaintainScaling();
  Obj.MaintainScaling();
  RS.RenderQueue->Dispatch(Counter);
  CHECK_EQ(Edits, 0);

  // a value set is still sent: the fill and the handle
  Obj.SetValue(0.5f);
  RS.RenderQueue->Dispatch(Counter);
  CHECK_EQ(Edits, 2);
}

namespace {
OverlayController& SliderOverlays() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  return *RS.GetOverlayController();
}

// a press, held (Released false) or let go, at X, Y on Thread's overlay.
// a press while one is already held is a hold repeat - the cursor moving
// while the button stays down - as the input side really reports it
void PressAt(int Thread, float X, float Y, bool Released, bool Repeat = false) {
  SliderOverlays().OverlayPressedCheck(PressActionCommand(
      ActionContext(X, Y, !Released, Thread, nullptr), Released, Repeat));
}

// a slider from 0 to 100 along 0.2 to 0.6 across, 0.5 down, on Thread's
// overlay, each value it is slid to kept in Values
struct HeldSlider {
  int Thread;
  EventBus Bus;
  EventQueue Queue{&Bus};
  std::vector<float> Values;
  GenericSlider Slider;

  explicit HeldSlider(int ThreadId)
      : Thread(ThreadId),
        Slider("held_slider", "test", std::vector<float>{0.2f, 0.5f},
               std::vector<float>{0.4f, 0.015f}, 0.f, 100.f, nullptr,
               [this](EventQueue&, float Value) { Values.push_back(Value); },
               &Queue, ThreadId) {
    SliderOverlays();
  }

  const UiElement& Find(const std::string& Name) const {
    const UiElement* Found = SliderOverlays().GetModel().Find(
        Name + "_" + std::to_string(Thread));
    REQUIRE(Found != nullptr);
    return *Found;
  }
};
}  // namespace

TEST_CASE("GenericSlider - a handle sits on the track at its value, "
          "overhanging it above and below") {
  HeldSlider Held(120);
  const UiElement Track = Held.Find("held_slider");
  UiElement Handle = Held.Find("held_slider_handle");
  CHECK(Handle.Visible);
  CHECK(Handle.Left + Handle.Width * 0.5f == doctest::Approx(Track.Left));
  CHECK_LT(Handle.Top, Track.Top);
  CHECK_GT(Handle.Top + Handle.Height, Track.Top + Track.Height);
  CHECK(Handle.Top + Handle.Height * 0.5f ==
        doctest::Approx(Track.Top + Track.Height * 0.5f));

  Held.Slider.SetValue(75.f);
  SliderOverlays();
  Handle = Held.Find("held_slider_handle");
  CHECK(Handle.Left + Handle.Width * 0.5f ==
        doctest::Approx(Track.Left + Track.Width * 0.75f));
  CHECK(Held.Find("held_slider_fill").Width ==
        doctest::Approx(Track.Width * 0.75f));

  Held.Slider.ChangeVisibility(false);
  SliderOverlays();
  CHECK_FALSE(Held.Find("held_slider_handle").Visible);
}

TEST_CASE("GenericSlider - a press on the track grabs the handle, which "
          "follows the cursor off the track until the release") {
  HeldSlider Held(121);
  PressAt(Held.Thread, 0.3f, 0.507f, false);
  // well above and below the track, and past either end - hold repeats of
  // the one press, which the grabbed handle answers all the same
  PressAt(Held.Thread, 0.5f, 0.2f, false, true);
  PressAt(Held.Thread, 0.9f, 0.9f, false, true);
  PressAt(Held.Thread, 0.0f, 0.5f, false, true);
  Held.Queue.Dispatch();
  REQUIRE_EQ(Held.Values.size(), 4);
  CHECK(Held.Values[0] == doctest::Approx(25.f));
  CHECK(Held.Values[1] == doctest::Approx(75.f));
  CHECK(Held.Values[2] == doctest::Approx(100.f));
  CHECK(Held.Values[3] == doctest::Approx(0.f));

  // let go, a held press off the track slides nothing
  PressAt(Held.Thread, 0.0f, 0.5f, true);
  PressAt(Held.Thread, 0.5f, 0.2f, false);
  PressAt(Held.Thread, 0.5f, 0.2f, true);
  Held.Queue.Dispatch();
  CHECK_EQ(Held.Values.size(), 4);
}

TEST_CASE("GenericSlider - the handle's overhang grabs it too, and a hidden "
          "slider lets go") {
  HeldSlider Held(122);
  Held.Slider.SetValue(50.f);
  SliderOverlays();
  const UiElement Handle = Held.Find("held_slider_handle");
  // above the track, on the handle
  PressAt(Held.Thread, 0.4f, Handle.Top + 0.001f, false);
  PressAt(Held.Thread, 0.5f, 0.1f, false, true);
  Held.Queue.Dispatch();
  REQUIRE_EQ(Held.Values.size(), 2);
  CHECK(Held.Values[1] == doctest::Approx(75.f));

  Held.Slider.ChangeVisibility(false);
  SliderOverlays();
  // a hold repeat on a slider that went hidden mid drag lets go of it
  PressAt(Held.Thread, 0.3f, 0.1f, false, true);
  Held.Queue.Dispatch();
  CHECK_EQ(Held.Values.size(), 2);
}
