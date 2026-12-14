// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <entt/entt.hpp>

#include "TestThreadIds.h"
#include "DetachedRenderQueue.h"
#include "core/ErrorReporter.h"
#include "input/InputEvent.h"
#include "instance/GameInstance.h"
#include "render/RenderSystem.h"
#include "sim/ECSHelper.h"
#include "sim/InstanceInboxEvent.h"
#include "sim/UnitRenderEvent.h"
#include "ui/OverlayController.h"

// leaving a game for the menu clears the world (ClearWorldEvent), and an
// instance whose player isn't in the game - on a menu, or paused - can't
// reach it: only the cursor and the pause button work (GameplayActiveEvent)

namespace {
SpawnUnitCommand UnitFor(int Owner) {
  return SpawnUnitCommand("freeze_unit_node", "unit.gltf", "freeze_unit_ent",
                          Vec3(0.f, 0.f, -5.f), Vec3(0.f, 1.f, 0.f),
                          {BiomeType::Plains}, 80.f, 12.f, 7.5f, Owner, 2.f);
}
SpawnCityCommand CityFor(int Owner) {
  return SpawnCityCommand("freeze_city_node", "city.gltf", "freeze_city_ent",
                          Vec3(1.f, 0.f, -5.f), Vec3(0.f, 1.f, 0.f),
                          {BiomeType::Plains}, 30, Owner);
}
}  // namespace

TEST_CASE("Clear world - every entity goes, with its render objects, and a "
          "player with a selection hears it is empty") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue Render;
  ECSHelper Factory(&Registry, &Reporter, Render.Links());

  int Destroyed = 0;
  Render.Bus.Subscribe<DestroyUnitRenderObjectsEvent>(
      [&Destroyed](const DestroyUnitRenderObjectsEvent&) { ++Destroyed; });
  EventBus PlayerBus;
  EventQueue PlayerInbox(&PlayerBus);
  std::vector<size_t> Heard;
  PlayerBus.Subscribe<SelectionResultEvent>(
      [&Heard](const SelectionResultEvent& Event) {
        Heard.push_back(Event.Result.Selection.size());
      });
  Factory.LinkInbox->Enqueue(RegisterPlayerInboxEvent(3, &PlayerInbox));

  const entt::entity Unit = Factory.SpawnUnit(UnitFor(3));
  Factory.SpawnUnit(UnitFor(4));
  Factory.SpawnCity(CityFor(4));
  // an entity with nothing on it is still the game's
  Registry.create();
  Registry.emplace<SelectedComponent>(Unit, 3, 0u);
  // registering the inbox posts the selection as it stands, before the clear
  Factory.LinkInbox->Dispatch();
  PlayerInbox.Dispatch();
  Render.Queue.Dispatch();
  Heard.clear();
  Destroyed = 0;

  Factory.LinkInbox->Enqueue(ClearWorldEvent{});
  Factory.ApplyQueuedCommands();
  Render.Queue.Dispatch();
  PlayerInbox.Dispatch();

  CHECK(Registry.view<entt::entity>().size() == 0);
  CHECK_EQ(Destroyed, 4);
  CHECK(Heard == std::vector<size_t>{0});

  // and a game started afterwards starts from nothing
  Factory.SpawnUnit(UnitFor(3));
  CHECK(Registry.view<entt::entity>().size() == 1);
}

TEST_CASE("Clear world - an empty world is left as it is") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue Render;
  ECSHelper Factory(&Registry, &Reporter, Render.Links());

  Factory.LinkInbox->Enqueue(ClearWorldEvent{});
  CHECK_NOTHROW(Factory.ApplyQueuedCommands());
  CHECK(Registry.view<entt::entity>().size() == 0);
}

namespace {
// overlay names carry the thread number, and the render side refuses a name
// twice, so each instance gets one of its own
int NextThread() {
  return NextTestThread();
}

// a keyboard and mouse instance, built as the overseer builds one, with the
// main thread's inbox it sends its pause presses up to
struct Instance {
  bool RenderReady = (RenderSystem::GetInstance().Init(), true);
  InputDevice Device{nullptr, InputDeviceType::KBM};
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue Render;
  ECSHelper Factory{&Registry, &Reporter, Render.Links()};
  EventBus MainBus;
  EventQueue MainInbox{&MainBus};
  int Pauses = 0;
  InteractionWheel* Wheel = nullptr;
  std::unique_ptr<GameInstance> Game;
  int Thread = NextThread();

  Instance() {
    auto Owner = std::make_unique<Player>(Thread);
    auto Translator = std::make_unique<InputTranslator>(
        &Device, 800.f, 600.f, Thread, std::vector<float>{800.f, 600.f});
    auto UIWheel = std::make_unique<InteractionWheel>(
        Translator.get(), Thread, &Factory, Owner.get());
    Wheel = UIWheel.get();
    auto Hud = std::make_unique<PlayerUI>(Owner.get(), Thread);
    Game = std::make_unique<GameInstance>(
        &Reporter, &MainInbox, &Device, std::move(Owner),
        std::move(Translator), std::move(UIWheel), std::move(Hud), Thread);
    MainBus.Subscribe<PauseActionCommand>(
        [this](const PauseActionCommand&) { ++Pauses; });
  }

  // a key pressed and let go, over two frames of the instance
  void Tap(SDL_Keycode Code) {
    for (bool Down : {true, false}) {
      SDL_KeyboardEvent Event{};
      Event.type = Down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
      Event.key = Code;
      Event.down = Down;
      Game->LocalQueue->Enqueue(RawKBEvent(Event, !Down));
      Frame();
    }
  }
  void Frame() {
    Game->Run(0.016f);
    MainInbox.Dispatch();
  }
  void SetActive(bool Active) {
    Game->LocalQueue->Enqueue(GameplayActiveEvent{Active});
    Frame();
  }
  // the simulation commands the instance has sent
  size_t CommandsSent() {
    return Factory.CommandQueue->Take().size() +
           Factory.LocalQueue->Take().size();
  }
};
}  // namespace

TEST_CASE("Freeze - an instance starts out of the game, where only the pause "
          "button reaches anything") {
  Instance Kbm;

  Kbm.Tap(SDLK_R);  // the wheel
  CHECK_FALSE(Kbm.Wheel->IsOpen());
  Kbm.Tap(SDLK_Q);  // back, which clears the selection
  CHECK_EQ(Kbm.CommandsSent(), 0u);

  Kbm.Tap(SDLK_ESCAPE);
  CHECK_EQ(Kbm.Pauses, 1);
}

TEST_CASE("Freeze - in the game everything works, and leaving it closes the "
          "wheel and stops it opening again") {
  Instance Kbm;
  Kbm.SetActive(true);

  Kbm.Tap(SDLK_R);
  CHECK(Kbm.Wheel->IsOpen());
  Kbm.Tap(SDLK_Q);
  CHECK_EQ(Kbm.CommandsSent(), 1u);

  Kbm.SetActive(false);
  CHECK_FALSE(Kbm.Wheel->IsOpen());
  Kbm.Tap(SDLK_R);
  CHECK_FALSE(Kbm.Wheel->IsOpen());
  Kbm.Tap(SDLK_ESCAPE);
  CHECK_EQ(Kbm.Pauses, 1);

  // and back in, as it was
  Kbm.SetActive(true);
  Kbm.Tap(SDLK_R);
  CHECK(Kbm.Wheel->IsOpen());
}

TEST_CASE("Freeze - being told the same thing twice changes nothing") {
  Instance Kbm;
  Kbm.SetActive(false);
  Kbm.SetActive(false);
  Kbm.Tap(SDLK_R);
  CHECK_FALSE(Kbm.Wheel->IsOpen());

  Kbm.SetActive(true);
  Kbm.SetActive(true);
  Kbm.Tap(SDLK_R);
  CHECK(Kbm.Wheel->IsOpen());
}

TEST_CASE("Freeze - the money bar along the top shows only in the game, not "
          "on the menus the instance starts on or goes back to") {
  Instance Kbm;
  RenderSystem& RS = RenderSystem::GetInstance();
  const auto Shown = [&RS, &Kbm](const std::string& Name) {
    RS.RenderQueue->Dispatch();
    const UiElement* Found = RS.GetOverlayController()->GetModel().Find(
        Name + "_" + std::to_string(Kbm.Thread));
    REQUIRE(Found != nullptr);
    return Found->Visible;
  };
  CHECK_FALSE(Shown("top_bar"));
  CHECK_FALSE(Shown("top_bar_money"));
  Kbm.SetActive(true);
  CHECK(Shown("top_bar"));
  CHECK(Shown("top_bar_money"));
  Kbm.SetActive(false);
  CHECK_FALSE(Shown("top_bar"));
  CHECK_FALSE(Shown("top_bar_money"));
}
