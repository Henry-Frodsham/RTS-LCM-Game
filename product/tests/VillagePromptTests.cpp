// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <optional>
#include <string>
#include <utility>
#include <variant>
#include <vector>

#include "DetachedRenderQueue.h"
#include "TestThreadIds.h"
#include "core/ErrorReporter.h"
#include "core/EventBus.h"
#include "core/EventQueue.h"
#include "input/InputTranslator.h"
#include "instance/Player.h"
#include "render/RenderSystem.h"
#include "sim/ECSHelper.h"
#include "ui/InteractionWheel.h"
#include "ui/VillagePrompt.h"

// VILLAGE on the interaction wheel asks which specialisation the village
// takes, offering only those the ground clicked allows, and founds it
// (FoundVillageCommand) once confirmed

namespace {
const Vec3 kGround(0.f, 1.f, 0.f);

// a lumber camp on forest or plains, and a pit on desert alone
std::vector<VillageChoice> Choices() {
  return {{"camp", "Camp", {BiomeType::Forest, BiomeType::Plains}},
          {"pit", "Pit", {BiomeType::Desert}}};
}

// a wheel wired as GameInstance wires it, its player's tab city offering
// VILLAGE for Cost, a click having found ground of Biome (none for no ground)
struct VillageWheelWorld {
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

  explicit VillageWheelWorld(std::optional<BiomeType> Biome,
                             int64_t Money = 500, int64_t Cost = 100) {
    Owner.Money = Money;
    Translator.Listen(InstanceBus);
    Wheel.Listen(InstanceBus, &InstanceInbox);
    WheelOption Village;
    Village.Kind = WheelActionKind::Village;
    Village.Label = "VILLAGE";
    Village.Cost = Cost;
    Village.Choices = Choices();
    SelectionResult Selected;
    Selected.Options = {Village};
    if (Biome.has_value()) {
      Selected.Ground.DidHit = true;
      Selected.Ground.HitPoint = kGround;
      Selected.Ground.HitBiome = *Biome;
    }
    Wheel.ApplySelectionResult(Selected);
    Wheel.OnContextActionCommand(
        ContextActionCommand(ActionContext(0.5f, 0.5f, true, Thread, nullptr)));
  }

  void PressVillage() {
    REQUIRE_EQ(Wheel.ShownOptions().size(), 1u);
    InstanceInbox.Enqueue(WheelSlotPressedCommand(0));
    InstanceInbox.Dispatch();
  }
  // the main thread pressing OK or CANCEL on the prompt
  void Press(bool Ok) {
    if (Ok) {
      InstanceInbox.Enqueue(VillageConfirmedCommand{});
    } else {
      InstanceInbox.Enqueue(VillageCancelledCommand{});
    }
    InstanceInbox.Dispatch();
  }
  std::vector<FoundVillageCommand> Ordered() {
    std::vector<FoundVillageCommand> Found;
    for (QueuedCommand& Queued : Factory.CommandQueue->Take()) {
      if (const auto* Village =
              std::get_if<FoundVillageCommand>(&Queued.Command)) {
        Found.push_back(*Village);
      }
    }
    return Found;
  }
};
}  // namespace

TEST_CASE("Village prompt - only the specialisations the ground allows are "
          "offered, the first of them chosen, and none opens nothing") {
  RenderSystem::GetInstance().Init();
  EventBus Bus;
  EventQueue Inbox{&Bus};
  InputDevice Device{nullptr, InputDeviceType::KBM};
  const int Thread = NextTestThread();
  InputTranslator Translator{&Device, 800.f, 600.f, Thread, {800.f, 600.f}};
  VillagePrompt Prompt(&Translator, &Inbox, Thread, Choices());
  CHECK_EQ(Prompt.AllowedOn(BiomeType::Plains), std::vector<bool>{true, false});
  CHECK_EQ(Prompt.AllowedOn(BiomeType::Desert), std::vector<bool>{false, true});
  CHECK_FALSE(Prompt.Open(kGround, BiomeType::Ice));
  CHECK_FALSE(Prompt.IsOpen());
  CHECK_FALSE(Prompt.Confirm(1).has_value());

  REQUIRE(Prompt.Open(kGround, BiomeType::Desert));
  CHECK(Prompt.IsOpen());
  const std::optional<FoundVillageCommand> Found = Prompt.Confirm(4);
  REQUIRE(Found.has_value());
  CHECK_EQ(Found->Specialisation, "pit");
  CHECK_EQ(Found->PlayerId, 4);
  CHECK_EQ(Found->Position, kGround);
  CHECK_FALSE(Prompt.IsOpen());
  CHECK_FALSE(Prompt.Confirm(4).has_value());

  // reopened elsewhere, the choice follows the ground, and cancelling drops it
  REQUIRE(Prompt.Open(kGround, BiomeType::Forest));
  CHECK(Prompt.Cancel());
  CHECK_FALSE(Prompt.Cancel());
  REQUIRE(Prompt.Open(kGround, BiomeType::Forest));
  CHECK_EQ(Prompt.Confirm(4)->Specialisation, "camp");
}

TEST_CASE("Village prompt - VILLAGE asks, and OK orders the village where the "
          "ground was clicked") {
  VillageWheelWorld World(BiomeType::Plains);
  World.PressVillage();
  CHECK(World.Wheel.IsFoundingVillage());
  CHECK_FALSE(World.Wheel.IsOpen());
  CHECK(World.Ordered().empty());

  World.Press(true);
  const std::vector<FoundVillageCommand> Sent = World.Ordered();
  REQUIRE_EQ(Sent.size(), 1u);
  CHECK_EQ(Sent[0].Specialisation, "camp");
  CHECK_EQ(Sent[0].Position, kGround);
  CHECK_EQ(Sent[0].PlayerId, World.Wheel.PlayerId());
  CHECK_FALSE(World.Wheel.IsFoundingVillage());
  // nothing waits for a second OK
  World.Press(true);
  CHECK(World.Ordered().empty());
}

TEST_CASE("Village prompt - CANCEL, BACK or a reset drop the village, "
          "leaving the wheel closed, as naming a city does") {
  VillageWheelWorld World(BiomeType::Forest);
  World.PressVillage();
  World.Press(false);
  CHECK_FALSE(World.Wheel.IsFoundingVillage());
  CHECK_FALSE(World.Wheel.IsOpen());
  CHECK(World.Ordered().empty());

  World.Wheel.OnContextActionCommand(ContextActionCommand(
      ActionContext(0.5f, 0.5f, true, World.Thread, nullptr)));
  World.PressVillage();
  World.Wheel.OnBackActionCommand(
      BackActionCommand(ActionContext(0.f, 0.f, true, World.Thread, nullptr)));
  CHECK_FALSE(World.Wheel.IsFoundingVillage());

  World.Wheel.OnContextActionCommand(ContextActionCommand(
      ActionContext(0.5f, 0.5f, true, World.Thread, nullptr)));
  World.PressVillage();
  World.Wheel.Reset();
  CHECK_FALSE(World.Wheel.IsFoundingVillage());
  World.Press(true);
  CHECK(World.Ordered().empty());
}

TEST_CASE("Village prompt - nothing is asked with no ground, on ground no "
          "specialisation allows, or when the player can't afford it") {
  VillageWheelWorld NoGround(std::nullopt);
  NoGround.PressVillage();
  CHECK_FALSE(NoGround.Wheel.IsFoundingVillage());

  VillageWheelWorld Ice(BiomeType::Ice);
  Ice.PressVillage();
  CHECK_FALSE(Ice.Wheel.IsFoundingVillage());
  Ice.Press(true);
  CHECK(Ice.Ordered().empty());

  VillageWheelWorld Poor(BiomeType::Plains, 50, 100);
  CHECK(Poor.Wheel.ShownOptions().empty());
}
