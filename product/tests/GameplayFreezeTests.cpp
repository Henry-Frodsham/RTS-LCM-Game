// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <numeric>
#include <string>
#include <utility>
#include <vector>

#include <entt/entt.hpp>

#include "TestThreadIds.h"
#include "DetachedRenderQueue.h"
#include "PlaceSettlement.h"
#include "TestGlobe.h"
#include "TestPlayerInbox.h"
#include "TestResources.h"
#include "engine/core/ErrorReporter.h"
#include "engine/input/InputEvent.h"
#include "engine/input/InputListener.h"
#include "instance/GameInstance.h"
#include "instance/Player.h"
#include "instance/instanceOverseer.h"
#include "engine/render/RenderSystem.h"
#include "render/WorldScene.h"
#include "sim/CityBuildings.h"
#include "sim/ECSHelper.h"
#include "sim/InstanceInboxEvent.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/Treasury.h"
#include "sim/UnitRenderEvent.h"
#include "sim/WorldManager.h"
#include "ui/InteractionWheelCallbackCommands.h"
#include "ui/LensBar.h"
#include "engine/ui/OverlayController.h"

// leaving a game for the menu clears the world (ClearWorldEvent) and each
// instance's part in it (ClearPlayerEvent), and an instance whose player
// isn't in the game - on a menu, or paused - can't reach it: only the cursor
// and the pause button work (GameplayActiveEvent)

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

TEST_CASE("Clear world - a player's money is back to what they started with, "
          "and their cities' pools with the cities") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue Render;
  ECSHelper Factory(&Registry, &Reporter, Render.Links());
  SetStartingMoney(&Registry, 200);
  // a city whose classes have put five coins each into its pool
  const entt::entity Town = Factory.SpawnCity(CityFor(3));
  Registry.get<CityBuildingsComponent>(Town).Pool.fill(5 * kMoneyPerCoin);
  // and a player who has been paid and charged since
  AddMoney(&Registry, 3, 50);
  CHECK(Spend(&Registry, 3, 70));
  CHECK_EQ(MoneyOf(Registry, 3), 180);

  Factory.LinkInbox->Enqueue(ClearWorldEvent{});
  Factory.ApplyQueuedCommands();

  CHECK_EQ(MoneyOf(Registry, 3), 200);
  // nobody has been paid or charged, so nobody's money is written down
  CHECK(Registry.ctx().get<Treasury>().Money.empty());
  CHECK(Registry.view<CityBuildingsComponent>().empty());
}

TEST_CASE("Clear world - commands given for the game that ended are dropped, "
          "and the next game's are numbered from the first") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue Render;
  ECSHelper Factory(&Registry, &Reporter, Render.Links());
  Factory.CommandQueue->Enqueue(ClearSelectionCommand(3));
  Factory.ApplyQueuedCommands();
  Factory.CommandQueue->Enqueue(ClearSelectionCommand(3));
  Factory.LocalQueue->Enqueue(ClearSelectionCommand(3));

  // given for a game that is over before the simulation has taken them
  Factory.CommandQueue->Enqueue(UnitFor(3));
  Factory.LocalQueue->Enqueue(ClearSelectionCommand(3));
  Factory.LinkInbox->Enqueue(ClearWorldEvent{});
  Factory.ApplyQueuedCommands();

  CHECK(Registry.view<entt::entity>().size() == 0);
  CHECK(Factory.CommandQueue->Empty());
  CHECK(Factory.LocalQueue->Empty());

  // the clear's own tick took number 0, as a new simulation's first tick
  // does, so the next game's first command is the tick after it, and its
  // player's first
  Factory.CommandQueue->Enqueue(UnitFor(3));
  const std::vector<QueuedCommand> Next = Factory.CommandQueue->Take();
  REQUIRE_EQ(Next.size(), 1u);
  CHECK_EQ(Next[0].Tick, 1u);
  CHECK_EQ(Next[0].Sequence, 0u);
}

TEST_CASE("Clear world - a player is forgotten, and told everything again "
          "when the next game registers their inbox") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue Render;
  ECSHelper Factory(&Registry, &Reporter, Render.Links());
  SetStartingMoney(&Registry, 200);
  TestPlayerInbox Inbox;
  Inbox.RegisterWith(&Factory, 3);
  Factory.SendMoney();
  CHECK_EQ(Inbox.TakeMoney(), std::vector<int64_t>{200});
  // not told twice
  Factory.SendMoney();
  CHECK(Inbox.TakeMoney().empty());

  Factory.LinkInbox->Enqueue(ClearWorldEvent{});
  Factory.ApplyQueuedCommands();
  // the game is over: nothing is sent to an inbox the player hasn't
  // registered for this one
  Factory.SendMoney();
  CHECK(Inbox.TakeMoney().empty());

  // the next game registers them again, and they are told their money,
  // though it is what they were last told
  Inbox.RegisterWith(&Factory, 3);
  Factory.SendMoney();
  CHECK_EQ(Inbox.TakeMoney(), std::vector<int64_t>{200});
}

namespace {
constexpr auto kPeasants = static_cast<std::size_t>(SocialClass::Peasants);

const std::vector<BiomeType> kEveryBiome = AllBiomes();

// one more unit than a tick steps path searches for, so that which search
// waits its turn is part of what the simulation computes
// (Pathfinder::SearchesPerTick)
constexpr int kArmy = 65;

// a town for Owner on Tile, whose peasants work a mill and pay their owner
SpawnCityCommand TownFor(const Globe& G, uint32_t Tile, int Owner) {
  SpawnCityCommand Town("n", "", "e", G.GetTileSurfacePosition(Tile),
                        G.GetTileSurfaceNormal(Tile), kEveryBiome, 0, Owner);
  Town.Population.Start = 10;
  Town.Population.Mix[kPeasants] = 100;
  Town.Population.SecondsPerPerson = 1.f;
  Town.Population.Wages[kPeasants] = 100;
  Town.Population.Taxes[kPeasants] = 10;
  Town.Population.Savings[kPeasants] = 100;
  Town.Population.Needs[kPeasants] = Basic(Rates({{kMeat, 50}}));
  Town.Resources = TestGoods();
  Town.StartingStock = 50;
  BuildingSpec Mill;
  Mill.Name = Mill.Label = "mill";
  Mill.Staff[kPeasants] = 1;
  Mill.Levels = 4;
  Mill.HasLevels = true;
  Mill.PerMinute = Rates({{kStone, 100}});
  Mill.Inputs = Mill.Upkeep = Rates();
  Mill.Cost = 100;
  Town.Buildings.Buildings = {Mill};
  return Town;
}

// a game for two players on G: each founds a town, and an army is sent from
// one tile to the tiles furthest from it, every unit to a goal of its own.
// the units it placed, in the order they were placed
std::vector<entt::entity> Begin(WorldManager* WM, const Globe& G) {
  const uint32_t Home = 0;
  const Vec3 HomeAt = G.GetTileSurfacePosition(Home);
  WM->CompFactory->SpawnCity(TownFor(G, Home, 1));
  WM->CompFactory->SpawnCity(
      TownFor(G, G.FindTileAt(-G.GetTile(Home).GetCenter()), 2));

  std::vector<uint32_t> Goals(G.GetTileCount());
  std::iota(Goals.begin(), Goals.end(), 0u);
  std::stable_sort(Goals.begin(), Goals.end(),
                   [&G, &HomeAt](uint32_t A, uint32_t B) {
                     return (G.GetTileSurfacePosition(A) - HomeAt)
                                .SquaredLength() >
                            (G.GetTileSurfacePosition(B) - HomeAt)
                                .SquaredLength();
                   });
  std::vector<entt::entity> Army;
  for (int i = 0; i < kArmy; ++i) {
    const uint32_t Goal = Goals[static_cast<std::size_t>(i)];
    const entt::entity Unit = WM->CompFactory->SpawnUnit(SpawnUnitCommand(
        "n", "unit.gltf", "e", HomeAt, G.GetTileSurfaceNormal(Home),
        kEveryBiome, 100.f, 0.05f, 20.f, 1, 2.f));
    WM->CompFactory->CommandQueue->Enqueue(MoveUnitCommand(
        Unit, G.GetTileSurfacePosition(Goal), G.GetTileSurfaceNormal(Goal),
        G.GetTile(Goal).GetBiome(), 1));
    Army.push_back(Unit);
  }
  return Army;
}
}  // namespace

TEST_CASE("Clear world - a game played after a clear is the game a new "
          "simulation would play") {
  const Globe& G = TestGlobe();
  DetachedRenderQueue NoRenderer;
  SimulationLinks Links = NoRenderer.Links();
  Links.World = &G;
  WorldManager Played(Links);
  WorldManager Fresh(Links);

  // a game, with a command still waiting, and then the menu
  Begin(&Played, G);
  for (int Tick = 0; Tick < 30; ++Tick) {
    Played.Step();
  }
  Played.CompFactory->CommandQueue->Enqueue(UnitFor(3));
  Played.CompFactory->LinkInbox->Enqueue(ClearWorldEvent{});
  Played.Step();
  CHECK(Played.GetRegistry().view<entt::entity>().empty());

  // the same game on both, command for command and tick for tick. what the
  // simulation computes depends on its money, on the entity ids it hands out
  // and on which path search it steps first, so anything a game left behind
  // shows here
  const std::vector<entt::entity> Army = Begin(&Played, G);
  Begin(&Fresh, G);
  for (int Tick = 0; Tick < 60; ++Tick) {
    Played.Step();
    Fresh.Step();
    CHECK_EQ(HashSimulation(Played.GetRegistry()),
             HashSimulation(Fresh.GetRegistry()));
  }

  // and the game is one that moved
  int Moved = 0;
  for (const entt::entity Unit : Army) {
    Moved += Played.GetRegistry().get<TransformComponent>(Unit).Position !=
             G.GetTileSurfacePosition(0);
  }
  CHECK_GT(Moved, 0);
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
  Player* Owner = nullptr;
  InteractionWheel* Wheel = nullptr;
  std::unique_ptr<GameInstance> Game;
  int Thread = NextThread();

  Instance() {
    auto Made = std::make_unique<Player>(Thread);
    Owner = Made.get();
    auto Translator = std::make_unique<InputTranslator>(
        &Device, 800.f, 600.f, Thread, std::vector<float>{800.f, 600.f});
    auto UIWheel = std::make_unique<InteractionWheel>(
        Translator.get(), Thread, &Factory, Owner);
    Wheel = UIWheel.get();
    auto Hud = std::make_unique<PlayerUI>(Owner, Thread);
    Game = std::make_unique<GameInstance>(
        &Reporter, &MainInbox, &Device, std::move(Made),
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
  // what the render side shows of the element called Name, for this
  // instance's thread
  const UiElement* Shown(const std::string& Name) {
    RenderSystem::GetInstance().RenderQueue->Dispatch();
    const UiElement* Found =
        RenderSystem::GetInstance()
            .GetOverlayController()
            ->GetModel()
            .Find(Name + "_" + std::to_string(Thread));
    REQUIRE(Found != nullptr);
    return Found;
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
  CHECK_FALSE(Kbm.Shown("top_bar")->Visible);
  CHECK_FALSE(Kbm.Shown("top_bar_money")->Visible);
  Kbm.SetActive(true);
  CHECK(Kbm.Shown("top_bar")->Visible);
  CHECK(Kbm.Shown("top_bar_money")->Visible);
  Kbm.SetActive(false);
  CHECK_FALSE(Kbm.Shown("top_bar")->Visible);
  CHECK_FALSE(Kbm.Shown("top_bar_money")->Visible);
}

TEST_CASE("Clear player - the instance is left as it was when it was first "
          "made") {
  Instance Kbm;
  Kbm.SetActive(true);
  // a player in the middle of a game: money and a pool on the bar, a city on
  // their tab, a caravan selected, the lens on, a unit selected, and a city
  // of their own waiting for its name
  Kbm.Game->LocalQueue->Enqueue(MoneyEvent(150, 30, 40));
  Kbm.Game->LocalQueue->Enqueue(UnitProgressEvent(250.f));
  SelectionResult Result;
  Result.Selection = {static_cast<entt::entity>(7)};
  Result.City = std::string("Sargot");
  Result.Ground.DidHit = true;
  Result.Ground.HitPoint = Vec3(1.f, 0.f, 0.f);
  Result.Ground.SurfaceNormal = Vec3::UnitY();
  Result.Ground.HitBiome = BiomeType::Plains;
  WheelOption Found;
  Found.Kind = WheelActionKind::Spawn;
  Found.Label = "CITY";
  Found.Blueprint = "city";
  Found.Archetype = EntityArchetype::City;
  Found.Biomes = {BiomeType::Plains};
  Result.Options = {Found};
  Kbm.Game->LocalQueue->Enqueue(SelectionResultEvent(Result));
  CaravanReport Caravan;
  Caravan.Home = "Ashford";
  Kbm.Game->LocalQueue->Enqueue(CaravanEvent(Caravan));
  Kbm.Game->LocalQueue->Enqueue(SetLensEnabledCommand{true});
  Kbm.Game->LocalQueue->Enqueue(AssignPlayerIdEvent{9});
  Kbm.Frame();
  // it stands aside once the city is being placed
  CHECK(Kbm.Shown("city_tab_actions")->Visible);
  Kbm.Tap(SDLK_R);
  Kbm.Game->LocalQueue->Enqueue(WheelSlotPressedCommand(0));
  Kbm.Frame();
  LockSpot(Kbm.Wheel, Vec3(1.f, 0.f, 0.f));

  // all of it is there
  CHECK_EQ(Kbm.Owner->Money, 150);
  CHECK_EQ(Kbm.Owner->Cities, 1);
  CHECK_EQ(Kbm.Owner->AvailableUnits, 3);
  CHECK(Kbm.Owner->UnitProdProg == 50.f);
  CHECK(Kbm.Wheel->IsNamingCity());
  CHECK(Kbm.Wheel->HasSelection());
  CHECK_EQ(Kbm.Wheel->PlayerId(), 9);
  CHECK(Kbm.Shown("top_bar")->Visible);
  CHECK_EQ(Kbm.Shown("top_bar_money")->Caption, "Money: 150 (+0.3/min)");
  CHECK_EQ(Kbm.Shown("top_bar_pool")->Caption, "Pool: 40");
  CHECK(Kbm.Shown("caravan_panel_box")->Visible);
  CHECK(Kbm.Shown("city_name_entry")->Visible);
  CHECK_NE(Kbm.Shown("lens_bar_title")->Caption, "Lens");

  // what placing the city asked of the simulation
  Kbm.CommandsSent();
  Kbm.Game->LocalQueue->Enqueue(ClearPlayerEvent{});
  Kbm.Frame();

  CHECK_EQ(Kbm.Owner->Money, 0);
  CHECK_EQ(Kbm.Owner->Cities, 0);
  CHECK_EQ(Kbm.Owner->Units, 0);
  CHECK_EQ(Kbm.Owner->AvailableUnits, 1);
  CHECK(Kbm.Owner->UnitProdProg == 0.f);
  CHECK_FALSE(Kbm.Wheel->IsOpen());
  CHECK_FALSE(Kbm.Wheel->IsNamingCity());
  CHECK_FALSE(Kbm.Wheel->HasSelection());
  CHECK(Kbm.Wheel->Options().empty());
  CHECK_EQ(Kbm.Wheel->PlayerId(), Kbm.Thread);
  CHECK_FALSE(Kbm.Shown("top_bar")->Visible);
  CHECK_EQ(Kbm.Shown("top_bar_money")->Caption, "Money: 0");
  CHECK_EQ(Kbm.Shown("top_bar_pool")->Caption, "Pool: 0");
  CHECK_FALSE(Kbm.Shown("city_tab_actions")->Visible);
  CHECK_FALSE(Kbm.Shown("caravan_panel_box")->Visible);
  CHECK_FALSE(Kbm.Shown("city_name_entry")->Visible);
  CHECK_EQ(Kbm.Shown("lens_bar_title")->Caption, "Lens");
  // nothing was asked of the simulation, which has forgotten the game
  CHECK_EQ(Kbm.CommandsSent(), 0u);

  // and the next game starts with a wheel that offers nothing until the
  // simulation sends it something
  Kbm.SetActive(true);
  Kbm.Tap(SDLK_R);
  CHECK(Kbm.Wheel->IsOpen());
  CHECK(Kbm.Wheel->ShownOptions().empty());
}

TEST_CASE("Clear player - an instance that was never in a game is left as it "
          "is") {
  Instance Kbm;
  Kbm.Game->LocalQueue->Enqueue(ClearPlayerEvent{});
  CHECK_NOTHROW(Kbm.Frame());

  CHECK_FALSE(Kbm.Wheel->IsOpen());
  CHECK_EQ(Kbm.Wheel->PlayerId(), Kbm.Thread);
  CHECK_EQ(Kbm.Shown("top_bar_money")->Caption, "Money: 0");
  CHECK_EQ(Kbm.Shown("top_bar_pool")->Caption, "Pool: 0");
  CHECK_EQ(Kbm.CommandsSent(), 0u);
}

TEST_CASE("Player ids - a game gives them out once, and leaving it lets the "
          "next game give them out again") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  // the keyboard and mouse's viewport is the render side's to share: it is
  // left as it was found, whoever ends up claiming it
  struct Unclaim {
    ViewPortController* ViewPort;
    ~Unclaim() {
      ViewPort->RegisterControllingDevice(nullptr, 0);
      ViewPort->SendCameraTo(nullptr);
    }
  } Unclaimed{RS.GetPrimaryViewport()};
  InputListener Listener(RS.GetSDLWindow());
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue Render;
  ECSHelper Factory(&Registry, &Reporter, Render.Links());
  EventBus AppBus;
  EventQueue AppInbox(&AppBus);
  BS::thread_pool<> Workers(2);
  InstanceOverseer Overseer(&Listener, &Factory, &AppBus, &AppInbox, &Workers);
  Overseer.ReviseAndUpdate(0.f);
  REQUIRE_EQ(Overseer.GetInstances().size(), 1u);
  GameInstance* Seat = Overseer.GetInstances()[0].get();

  // a city each, making its owner a different amount a minute
  const auto Found = [&Factory, &Registry]() {
    Registry.get<CityStockComponent>(Factory.SpawnCity(CityFor(5))).Earned =
        30;
    Registry.get<CityStockComponent>(Factory.SpawnCity(CityFor(9))).Earned =
        70;
  };
  Found();
  std::vector<int64_t> Trends;
  EventBus Bus;
  Bus.Subscribe<MoneyEvent>(
      [&Trends](const MoneyEvent& Event) { Trends.push_back(Event.Trend); });
  const auto SentToSeat = [&Seat, &Bus, &Trends]() {
    Seat->LocalQueue->Dispatch(Bus);
    return std::exchange(Trends, {});
  };

  Overseer.AssignPlayerIds(5);
  Overseer.AssignPlayerIds(9);
  Overseer.ReviseAndUpdate(0.f);
  CHECK_EQ(RS.GetPrimaryViewport()->GetViewerPlayerId(), 5);
  Factory.ApplyQueuedCommands();
  Factory.SendMoney();
  CHECK(SentToSeat() == std::vector<int64_t>{30});

  // the game is left: the simulation forgets the player, and the next game
  // gives the ids out again
  Overseer.ForgetPlayerIds();
  CHECK_EQ(RS.GetPrimaryViewport()->GetViewerPlayerId(), Seat->InstanceNumber);
  Factory.LinkInbox->Enqueue(ClearWorldEvent{});
  Factory.ApplyQueuedCommands();
  Found();
  Overseer.AssignPlayerIds(9);
  Overseer.ReviseAndUpdate(0.f);
  CHECK_EQ(RS.GetPrimaryViewport()->GetViewerPlayerId(), 9);
  Factory.ApplyQueuedCommands();
  Factory.SendMoney();
  CHECK(SentToSeat() == std::vector<int64_t>{70});
}

// ---------------------------------------------------- turning with W, A, S, D

namespace {
// what the instance's camera was asked to turn by, summed over its frames
struct OrbitWatch {
  Instance& Kbm;
  Vec2 Total{0.f, 0.f};
  explicit OrbitWatch(Instance& I) : Kbm(I) {
    Kbm.MainBus.Subscribe<UpstreamOrbitViewport2DEvent>(
        [this](const UpstreamOrbitViewport2DEvent& Event) {
          Total = Vec2(Total.x + Event.RelativeMotion.x,
                       Total.y + Event.RelativeMotion.y);
        });
  }
  // a number of frames with Held down, then Held let go of
  Vec2 Hold(SDL_Keycode Held, int Frames = 5) {
    Total = Vec2(0.f, 0.f);
    Key(Held, true);
    for (int i = 0; i < Frames; ++i) Kbm.Frame();
    return Total;
  }
  void Key(SDL_Keycode Code, bool Down) {
    SDL_KeyboardEvent Event{};
    Event.type = Down ? SDL_EVENT_KEY_DOWN : SDL_EVENT_KEY_UP;
    Event.key = Code;
    Event.down = Down;
    Kbm.Game->LocalQueue->Enqueue(RawKBEvent(Event, !Down));
  }
};
}  // namespace

TEST_CASE("Keyboard orbit - W, A, S and D turn the globe down, right, up "
          "and left, so the view goes up, left, down and right") {
  Instance Kbm;
  OrbitWatch Watch(Kbm);
  Kbm.SetActive(true);
  const Vec2 Up = Watch.Hold(SDLK_W);
  Watch.Key(SDLK_W, false);
  Kbm.Frame();
  const Vec2 Left = Watch.Hold(SDLK_A);
  Watch.Key(SDLK_A, false);
  Kbm.Frame();
  const Vec2 Down = Watch.Hold(SDLK_S);
  Watch.Key(SDLK_S, false);
  Kbm.Frame();
  const Vec2 Right = Watch.Hold(SDLK_D);
  Watch.Key(SDLK_D, false);
  Kbm.Frame();
  CHECK_GT(Up.y, 0.f);
  CHECK_EQ(Up.x, 0.f);
  CHECK_GT(Left.x, 0.f);
  CHECK_EQ(Left.y, 0.f);
  CHECK_LT(Down.y, 0.f);
  CHECK_LT(Right.x, 0.f);
  // and the same distance each way
  CHECK_EQ(Up.y, -Down.y);
  CHECK_EQ(Left.x, -Right.x);
}

TEST_CASE("Keyboard orbit - opposite keys cancel, and a key let go of stops "
          "the turn") {
  Instance Kbm;
  OrbitWatch Watch(Kbm);
  Kbm.SetActive(true);
  Watch.Key(SDLK_A, true);
  CHECK_EQ(Watch.Hold(SDLK_D).x, 0.f);
  Watch.Key(SDLK_A, false);
  Watch.Key(SDLK_D, false);
  Kbm.Frame();
  Watch.Total = Vec2(0.f, 0.f);
  Kbm.Frame();
  Kbm.Frame();
  CHECK(Watch.Total == Vec2(0.f, 0.f));
}

TEST_CASE("Keyboard orbit - nothing turns outside a game") {
  Instance Kbm;
  OrbitWatch Watch(Kbm);
  CHECK(Watch.Hold(SDLK_W) == Vec2(0.f, 0.f));
}

TEST_CASE("Keyboard orbit - locked while the wheel is open") {
  Instance Kbm;
  OrbitWatch Watch(Kbm);
  Kbm.SetActive(true);
  Kbm.Tap(SDLK_R);
  REQUIRE(Kbm.Wheel->IsOpen());
  CHECK(Watch.Hold(SDLK_D) == Vec2(0.f, 0.f));
}

TEST_CASE("Keyboard orbit - locked while a city's tab is open, and turning "
          "again once it closes") {
  Instance Kbm;
  OrbitWatch Watch(Kbm);
  Kbm.SetActive(true);
  SelectionResult Result;
  Result.Selection = {static_cast<entt::entity>(7)};
  Result.City = std::string("Sargot");
  Kbm.Game->LocalQueue->Enqueue(SelectionResultEvent(Result));
  Kbm.Frame();
  REQUIRE(Kbm.Shown("city_tab_actions")->Visible);
  CHECK(Watch.Hold(SDLK_D) == Vec2(0.f, 0.f));
  Watch.Key(SDLK_D, false);
  Kbm.Frame();

  Kbm.Game->LocalQueue->Enqueue(SelectionResultEvent(SelectionResult{}));
  Kbm.Frame();
  REQUIRE_FALSE(Kbm.Shown("city_tab_actions")->Visible);
  CHECK_LT(Watch.Hold(SDLK_D).x, 0.f);
}

TEST_CASE("Keyboard orbit - letters typed into a name don't turn the globe, "
          "and one held when typing began stops") {
  Instance Kbm;
  OrbitWatch Watch(Kbm);
  Kbm.SetActive(true);
  Kbm.Game->LocalQueue->Enqueue(AssignPlayerIdEvent{9});
  SelectionResult Result;
  Result.Ground.DidHit = true;
  Result.Ground.HitPoint = Vec3(1.f, 0.f, 0.f);
  Result.Ground.SurfaceNormal = Vec3::UnitY();
  Result.Ground.HitBiome = BiomeType::Plains;
  WheelOption Found;
  Found.Kind = WheelActionKind::Spawn;
  Found.Label = "CITY";
  Found.Blueprint = "city";
  Found.Archetype = EntityArchetype::City;
  Found.Biomes = {BiomeType::Plains};
  Result.Options = {Found};
  Kbm.Game->LocalQueue->Enqueue(SelectionResultEvent(Result));
  Kbm.Frame();
  Kbm.Tap(SDLK_R);
  Watch.Key(SDLK_W, true);
  Kbm.Frame();
  Kbm.Game->LocalQueue->Enqueue(WheelSlotPressedCommand(0));
  Kbm.Frame();
  LockSpot(Kbm.Wheel, Vec3(1.f, 0.f, 0.f));
  REQUIRE(Kbm.Wheel->IsNamingCity());
  Watch.Total = Vec2(0.f, 0.f);
  Kbm.Frame();
  Watch.Key(SDLK_A, true);
  Kbm.Frame();
  Kbm.Frame();
  CHECK(Watch.Total == Vec2(0.f, 0.f));
}
