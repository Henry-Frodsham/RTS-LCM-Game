// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "DetachedRenderQueue.h"
#include "TestThreadIds.h"
#include "engine/core/ErrorReporter.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/render/RenderSystem.h"
#include "engine/ui/OverlayController.h"
#include "input/InputTranslator.h"
#include "instance/Player.h"
#include "sim/ECSHelper.h"
#include "sim/WorldEvent.h"
#include "ui/InteractionWheel.h"

// BUILD ROAD asks for the road's end, with a preview following the cursor,
// then for a confirmation, and picks nothing else on the way

namespace {
OverlayController& Overlays() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  return *RS.GetOverlayController();
}

// the element Name of player Thread's UI, as the render side has it now
const UiElement* Drawn(const std::string& Name, int Thread) {
  return Overlays().GetModel().Find(Name + "_" + std::to_string(Thread));
}

bool Shows(const std::string& Name, int Thread) {
  const UiElement* Element = Drawn(Name, Thread);
  return Element != nullptr && Element->Visible;
}

GlobeRayHit HitOn(uint32_t Tile, const Vec3& At) {
  GlobeRayHit Hit;
  Hit.DidHit = true;
  Hit.TileID = Tile;
  Hit.HitPoint = At;
  return Hit;
}

// a wheel wired as GameInstance wires it, selecting something that can build
// roads
struct RoadWheelWorld {
  bool RenderReady = (RenderSystem::GetInstance().Init(), true);
  InputDevice Device{nullptr, InputDeviceType::KBM};
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  EventBus InstanceBus;
  EventQueue InstanceInbox{&InstanceBus};
  int Thread = NextTestThread();
  Player Owner{Thread};
  InputTranslator Translator{&Device, 800.f, 600.f, Thread, {800.f, 600.f}};
  InteractionWheel Wheel{&Translator, Thread, &Factory, &Owner};

  RoadWheelWorld() {
    Translator.Listen(InstanceBus);
    Wheel.Listen(InstanceBus, &InstanceInbox);
    WheelOption Road;
    Road.Kind = WheelActionKind::Road;
    Road.Label = "BUILD ROAD";
    SelectionResult Selected;
    Selected.Options = {Road};
    Wheel.ApplySelectionResult(Selected);
    Wheel.OnContextActionCommand(
        ContextActionCommand(ActionContext(0.5f, 0.5f, true, Thread, nullptr)));
  }

  void PressBuildRoad() {
    REQUIRE_EQ(Wheel.ShownOptions().size(), 1u);
    InstanceInbox.Enqueue(WheelSlotPressedCommand(0));
    InstanceInbox.Dispatch();
  }

  // the main thread pressing a button of the "Build road?" popup
  void Press(bool Confirm) {
    if (Confirm) {
      InstanceInbox.Enqueue(RoadBuildConfirmedCommand{});
    } else {
      InstanceInbox.Enqueue(RoadBuildCancelledCommand{});
    }
    InstanceInbox.Dispatch();
  }

  // the simulation's answer for the road previewed to At
  void Answer(const Vec3& At, bool Valid = true) {
    RoadQuoteEvent Quote;
    Quote.Position = At;
    Quote.Valid = Valid;
    Quote.Affordable = Valid;
    Wheel.ApplyRoadQuote(Quote);
  }
  void LockEnd() {
    Wheel.ConfirmRoadEnd(HitOn(4, Vec3(0, 1, 0)));
    Answer(Vec3(0, 1, 0));
  }

  void ContextAction() {
    Wheel.OnContextActionCommand(
        ContextActionCommand(ActionContext(0.5f, 0.5f, true, Thread, nullptr)));
  }

  // what the wheel has asked of the simulation since the last call
  std::vector<SimCommand> Local() {
    std::vector<SimCommand> Commands;
    for (QueuedCommand& Queued : Factory.LocalQueue->Take()) {
      Commands.push_back(std::move(Queued.Command));
    }
    return Commands;
  }
  std::vector<SimCommand> Ordered() {
    std::vector<SimCommand> Commands;
    for (QueuedCommand& Queued : Factory.CommandQueue->Take()) {
      Commands.push_back(std::move(Queued.Command));
    }
    return Commands;
  }

  bool EndPromptShown() { return Shows("road_end_title_text", Thread); }
  bool BuildPromptShown() { return Shows("road_build_title_text", Thread); }
};

template <typename T>
const T* As(const std::vector<SimCommand>& Commands, std::size_t Index) {
  return Index < Commands.size() ? std::get_if<T>(&Commands[Index]) : nullptr;
}
}  // namespace

TEST_CASE("Road placement - BUILD ROAD asks for the end of the road and "
          "orders nothing yet") {
  RoadWheelWorld World;
  World.Local();
  CHECK_FALSE(World.Wheel.IsPlacingRoad());
  World.PressBuildRoad();

  CHECK(World.Wheel.IsPlacingRoad());
  CHECK(World.Wheel.IsPickingRoadEnd());
  CHECK_FALSE(World.Wheel.IsOpen());
  CHECK(World.EndPromptShown());
  CHECK_FALSE(World.BuildPromptShown());
  const UiElement* Title = Drawn("road_end_title_text", World.Thread);
  REQUIRE(Title != nullptr);
  CHECK_EQ(Title->Caption, "Confirm road end");
  const UiElement* Hint = Drawn("road_end_hint_text", World.Thread);
  REQUIRE(Hint != nullptr);
  CHECK_EQ(Hint->Caption, "Press the interaction wheel bind to cancel");
  CHECK(World.Local().empty());
  CHECK(World.Ordered().empty());
}

TEST_CASE("Road placement - the road's path is previewed once for each tile "
          "the cursor is over, and only while the end is being picked") {
  RoadWheelWorld World;
  World.Wheel.PreviewRoadEnd(HitOn(3, Vec3(1, 0, 0)));
  CHECK(World.Local().empty());

  World.PressBuildRoad();
  World.Wheel.PreviewRoadEnd(HitOn(3, Vec3(1, 0, 0)));
  World.Wheel.PreviewRoadEnd(HitOn(3, Vec3(1.1f, 0, 0)));
  World.Wheel.PreviewRoadEnd(HitOn(4, Vec3(0, 1, 0)));
  const std::vector<SimCommand> Sent = World.Local();
  REQUIRE_EQ(Sent.size(), 2u);
  REQUIRE(As<PreviewRoadCommand>(Sent, 0) != nullptr);
  CHECK_EQ(As<PreviewRoadCommand>(Sent, 0)->Position, Vec3(1, 0, 0));
  CHECK_EQ(As<PreviewRoadCommand>(Sent, 0)->PlayerId, World.Wheel.PlayerId());
  REQUIRE(As<PreviewRoadCommand>(Sent, 1) != nullptr);
  CHECK_EQ(As<PreviewRoadCommand>(Sent, 1)->Position, Vec3(0, 1, 0));
}

TEST_CASE("Road placement - confirming the end locks the path and asks "
          "\"Build road?\"") {
  RoadWheelWorld World;
  World.PressBuildRoad();
  World.Wheel.PreviewRoadEnd(HitOn(3, Vec3(1, 0, 0)));
  World.Local();

  // the cursor crossed to another tile before the click: that one is drawn
  World.LockEnd();
  CHECK(World.Wheel.IsPlacingRoad());
  CHECK_FALSE(World.Wheel.IsPickingRoadEnd());
  CHECK_FALSE(World.EndPromptShown());
  CHECK(World.BuildPromptShown());
  const UiElement* Title = Drawn("road_build_title_text", World.Thread);
  REQUIRE(Title != nullptr);
  CHECK_EQ(Title->Caption, "Build road?");
  const std::vector<SimCommand> Locked = World.Local();
  REQUIRE_EQ(Locked.size(), 1u);
  REQUIRE(As<PreviewRoadCommand>(Locked, 0) != nullptr);
  CHECK_EQ(As<PreviewRoadCommand>(Locked, 0)->Position, Vec3(0, 1, 0));

  // locked: the cursor moving, or another click, changes nothing
  World.Wheel.PreviewRoadEnd(HitOn(9, Vec3(0, 0, 1)));
  World.Wheel.ConfirmRoadEnd(HitOn(9, Vec3(0, 0, 1)));
  CHECK(World.Local().empty());
  CHECK(World.BuildPromptShown());
}

TEST_CASE("Road placement - \"Build road?\" isn't asked until there is a path "
          "to the end clicked, and never with none") {
  const Vec3 Here(1, 0, 0);
  const Vec3 There(0, 1, 0);
  RoadWheelWorld World;
  World.PressBuildRoad();

  // known to have no path before the click: there is nothing to lock
  World.Wheel.PreviewRoadEnd(HitOn(3, Here));
  World.Answer(Here, false);
  World.Wheel.ConfirmRoadEnd(HitOn(3, Here));
  CHECK(World.Wheel.IsPickingRoadEnd());
  CHECK(World.EndPromptShown());
  CHECK_FALSE(World.BuildPromptShown());

  // clicked before the answer: it waits, and one for another tile, or a
  // CONFIRM, is not it
  World.Wheel.ConfirmRoadEnd(HitOn(4, There));
  CHECK_FALSE(World.BuildPromptShown());
  World.Answer(Here);
  World.Press(true);
  CHECK_FALSE(World.BuildPromptShown());
  CHECK(World.Ordered().empty());
  World.Answer(There, false);
  CHECK(World.Wheel.IsPickingRoadEnd());
  CHECK(World.EndPromptShown());
  CHECK_FALSE(World.BuildPromptShown());

  // a path found before the click is asked about at once
  World.Wheel.PreviewRoadEnd(HitOn(3, Here));
  World.Answer(Here);
  CHECK_FALSE(World.BuildPromptShown());
  World.Wheel.ConfirmRoadEnd(HitOn(3, Here));
  CHECK(World.BuildPromptShown());
}

TEST_CASE("Road placement - an end still waiting for its path is dropped by "
          "the wheel bind, and a late answer brings nothing back") {
  RoadWheelWorld World;
  World.PressBuildRoad();
  World.Wheel.ConfirmRoadEnd(HitOn(4, Vec3(0, 1, 0)));
  World.ContextAction();
  CHECK_FALSE(World.Wheel.IsPlacingRoad());
  World.Answer(Vec3(0, 1, 0));
  CHECK_FALSE(World.BuildPromptShown());
  World.ContextAction();
  World.PressBuildRoad();
  World.Answer(Vec3(0, 1, 0));
  CHECK(World.Wheel.IsPickingRoadEnd());
  CHECK_FALSE(World.BuildPromptShown());
}

TEST_CASE("Road placement - a click that found no ground picks no end") {
  RoadWheelWorld World;
  World.PressBuildRoad();
  GlobeRayHit Missed;
  World.Wheel.ConfirmRoadEnd(Missed);
  CHECK(World.Wheel.IsPickingRoadEnd());
  CHECK(World.EndPromptShown());
}

TEST_CASE("Road placement - CANCEL goes back to picking the end, which "
          "previews again") {
  RoadWheelWorld World;
  World.PressBuildRoad();
  World.LockEnd();
  World.Local();

  World.Press(false);
  CHECK(World.Wheel.IsPickingRoadEnd());
  CHECK(World.EndPromptShown());
  CHECK_FALSE(World.BuildPromptShown());
  CHECK(World.Ordered().empty());

  // the tile it was locked on is previewed again, as the line may be gone
  World.Wheel.PreviewRoadEnd(HitOn(4, Vec3(0, 1, 0)));
  CHECK_EQ(World.Local().size(), 1u);
}

TEST_CASE("Road placement - CONFIRM orders the road to the locked end") {
  RoadWheelWorld World;
  World.PressBuildRoad();
  World.LockEnd();
  World.Local();

  World.Press(true);
  const std::vector<SimCommand> Sent = World.Ordered();
  REQUIRE_EQ(Sent.size(), 1u);
  REQUIRE(As<BuildRoadCommand>(Sent, 0) != nullptr);
  CHECK_EQ(As<BuildRoadCommand>(Sent, 0)->Position, Vec3(0, 1, 0));
  CHECK_EQ(As<BuildRoadCommand>(Sent, 0)->PlayerId, World.Wheel.PlayerId());

  CHECK_FALSE(World.Wheel.IsPlacingRoad());
  CHECK_FALSE(World.EndPromptShown());
  CHECK_FALSE(World.BuildPromptShown());
  // the preview line is put away
  const std::vector<SimCommand> Cleared = World.Local();
  REQUIRE_EQ(Cleared.size(), 1u);
  CHECK(As<CancelPathPreviewCommand>(Cleared, 0) != nullptr);

  // a second press has nothing to confirm
  World.Press(true);
  CHECK(World.Ordered().empty());
}

TEST_CASE("Road placement - CONFIRM is remembered once, for the click that "
          "pressed it") {
  RoadWheelWorld World;
  CHECK_FALSE(World.Wheel.TakeRoadConfirmed());

  World.PressBuildRoad();
  World.LockEnd();
  World.Press(true);
  CHECK(World.Wheel.TakeRoadConfirmed());
  CHECK_FALSE(World.Wheel.TakeRoadConfirmed());
}

TEST_CASE("Road placement - CONFIRM with no road waiting is not remembered") {
  RoadWheelWorld World;
  World.Press(true);
  CHECK_FALSE(World.Wheel.TakeRoadConfirmed());
  CHECK(World.Ordered().empty());
}

TEST_CASE("Road placement - the interaction wheel bind cancels the road "
          "rather than opening the wheel, and so does BACK") {
  RoadWheelWorld World;
  World.PressBuildRoad();
  World.Local();
  World.ContextAction();
  CHECK_FALSE(World.Wheel.IsPlacingRoad());
  CHECK_FALSE(World.Wheel.IsOpen());
  CHECK_FALSE(World.EndPromptShown());
  CHECK(World.Ordered().empty());
  REQUIRE_EQ(World.Local().size(), 1u);

  // from the question, it steps back to picking the end first
  World.ContextAction();
  CHECK(World.Wheel.IsOpen());
  World.PressBuildRoad();
  World.LockEnd();
  World.ContextAction();
  CHECK(World.Wheel.IsPickingRoadEnd());
  World.Wheel.OnBackActionCommand(
      BackActionCommand(ActionContext(0.f, 0.f, true, World.Thread, nullptr)));
  CHECK_FALSE(World.Wheel.IsPlacingRoad());
  CHECK(World.Ordered().empty());
}

TEST_CASE("Road placement - a reset game forgets the road") {
  RoadWheelWorld World;
  World.PressBuildRoad();
  World.Wheel.Reset();
  CHECK_FALSE(World.Wheel.IsPlacingRoad());
  CHECK_FALSE(World.EndPromptShown());
}
