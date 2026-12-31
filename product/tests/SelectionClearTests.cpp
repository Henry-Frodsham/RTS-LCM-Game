// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "TestThreadIds.h"
#include "DetachedRenderQueue.h"
#include "sim/ECSHelper.h"
#include "engine/core/ErrorReporter.h"
#include "ui/InteractionWheel.h"
#include "input/InputTranslator.h"
#include "sim/InstanceInboxEvent.h"
#include "instance/Player.h"
#include "engine/render/RenderSystem.h"
#include "sim/SimulationLinks.h"
#include "TestGlobe.h"
#include "sim/TraversalComponents.h"
#include "sim/WorldEvent.h"

// BACK (Q on a keyboard, B on a pad) is what empties the selection: a click
// away from your units is an order to face (see ClickSelectionTests.cpp).
// these cover the interaction wheel's side of that: it passes the gesture to
// the simulation as a command, and its selection only changes when the
// simulation's answer comes back

namespace {
// thread numbers are baked into every overlay name an InputTranslator and an
// InteractionWheel create, and ogre refuses a second element by the same
// name. starting well clear of the numbers real instances and other tests use
// keeps these from colliding with anything
int NextThreadNumber() {
  return NextTestThread();
}

struct WheelFixture {
  InputDevice Device{nullptr, InputDeviceType::KBM};
  entt::registry Registry;
  ErrorReporter Reporter;
  // no globe for a click to meet the ground on first, whatever another test
  // has left in WorldScene: the clicks below are aimed at units alone
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};

  // the instance's inbox, which the simulation sends the wheel's results to
  EventBus InstanceBus;
  EventQueue InstanceInbox{&InstanceBus};

  // the wheel's thread number is also its player's id in the simulation
  int PlayerId;
  Player* Owner;
  InputTranslator* Translator;
  InteractionWheel* Wheel;

  WheelFixture() {
    RenderSystem::GetInstance().Init();
    PlayerId = NextThreadNumber();
    Owner = new Player(PlayerId);
    Translator = new InputTranslator(&Device, 800.f, 600.f, PlayerId,
                                     {800.f, 600.f});
    Wheel = new InteractionWheel(Translator, PlayerId, &Factory, Owner);
    InstanceBus.Subscribe<SelectionResultEvent>(
        [this](const SelectionResultEvent& Event) {
          Wheel->ApplySelectionResult(Event.Result);
        });
    Factory.LinkInbox->Enqueue(
        RegisterPlayerInboxEvent(PlayerId, &InstanceInbox));
  }

  ~WheelFixture() {
    delete Wheel;
    delete Translator;
    delete Owner;
  }

  // the start of an instance frame: whatever has reached its inbox
  void InstanceFrame() { InstanceInbox.Dispatch(); }

  // one frame of the instance, then one tick of the simulation, then the
  // next frame of the instance: the wheel sends whatever it was asked, the
  // simulation answers, and the wheel takes the answer
  void RoundTrip() {
    InstanceFrame();
    Factory.ApplyQueuedCommands();
    InstanceFrame();
  }

  // each unit a little further along x than the last, so a click can tell
  // them apart
  entt::entity MakeUnit(int OwnerId) {
    const entt::entity Unit = Registry.create();
    Registry.emplace<OwnershipComponent>(Unit, OwnerId);
    Registry.emplace<SelectableComponent>(Unit, 0.01f, 0.1f);
    Registry.emplace<DestroyableComponent>(Unit);
    Registry.emplace<TransformComponent>(
        Unit, Vec3(0.1f * static_cast<float>(UnitsMade++), 0.f, 0.f),
        Vec3::UnitY());
    return Unit;
  }
  int UnitsMade = 0;

  // what PlayerGeneralControl sends for a click straight down onto Unit
  void Click(entt::entity Unit, bool Additive) {
    const Vec3 Above =
        Registry.get<TransformComponent>(Unit).Position + Vec3::UnitY();
    Factory.CommandQueue->Enqueue(SelectAtCursorCommand(
        PlayerId, SimRay(Above, -Vec3::UnitY()), Additive));
  }

  // puts one more owned unit into the selection with an add-modifier click
  entt::entity SelectAUnit() {
    const entt::entity Unit = MakeUnit(PlayerId);
    Click(Unit, true);
    RoundTrip();
    return Unit;
  }

  void PressBack() {
    const ActionContext Context(0.5f, 0.5f, true, 0, nullptr);
    Wheel->OnBackActionCommand(BackActionCommand(Context));
  }
};
}  // namespace

TEST_CASE("Selection - the wheel's selection is what the simulation "
         "reports") {
  WheelFixture Fixture;
  const entt::entity Unit = Fixture.SelectAUnit();

  CHECK(Fixture.Wheel->HasSelection());
  CHECK(Fixture.Factory.SelectionOf(Fixture.PlayerId) ==
        std::vector<entt::entity>{Unit});
}

TEST_CASE("Selection - a click only changes the wheel's selection once the "
         "simulation has answered") {
  WheelFixture Fixture;
  const entt::entity Unit = Fixture.MakeUnit(Fixture.PlayerId);

  Fixture.Click(Unit, false);
  Fixture.InstanceFrame();
  CHECK_FALSE(Fixture.Wheel->HasSelection());

  Fixture.Factory.ApplyQueuedCommands();
  Fixture.InstanceFrame();
  CHECK(Fixture.Wheel->HasSelection());
}

TEST_CASE("Selection - a click on somebody else's unit selects nothing") {
  WheelFixture Fixture;
  const entt::entity Enemy = Fixture.MakeUnit(Fixture.PlayerId + 1000);

  Fixture.Click(Enemy, false);
  Fixture.RoundTrip();

  CHECK_FALSE(Fixture.Wheel->HasSelection());
}

TEST_CASE("Selection - a selected unit that dies leaves the wheel's "
         "selection once the simulation reports it") {
  WheelFixture Fixture;
  const entt::entity Doomed = Fixture.SelectAUnit();
  REQUIRE(Fixture.Wheel->HasSelection());

  Fixture.Factory.CommandQueue->Enqueue(
      DestroyEntityCommand(Doomed, Fixture.PlayerId));
  Fixture.RoundTrip();

  CHECK_FALSE(Fixture.Wheel->HasSelection());
}

TEST_CASE("Selection clearing - BACK empties the selection") {
  WheelFixture Fixture;
  Fixture.SelectAUnit();
  REQUIRE(Fixture.Wheel->HasSelection());

  Fixture.PressBack();
  Fixture.RoundTrip();

  CHECK_FALSE(Fixture.Wheel->HasSelection());
  CHECK(Fixture.Factory.SelectionOf(Fixture.PlayerId).empty());
}

TEST_CASE("Selection clearing - BACK empties a selection holding several "
         "units at once") {
  WheelFixture Fixture;
  Fixture.SelectAUnit();
  Fixture.SelectAUnit();
  Fixture.SelectAUnit();
  REQUIRE(Fixture.Factory.SelectionOf(Fixture.PlayerId).size() == 3);

  Fixture.PressBack();
  Fixture.RoundTrip();

  CHECK_FALSE(Fixture.Wheel->HasSelection());
}

TEST_CASE("Selection - once the game gives the wheel a player id, its "
          "commands carry that id rather than its instance number") {
  WheelFixture Fixture;
  CHECK_EQ(Fixture.Wheel->PlayerId(), Fixture.PlayerId);
  const int Given = Fixture.PlayerId + 100;
  Fixture.Wheel->SetPlayerId(Given);
  CHECK_EQ(Fixture.Wheel->PlayerId(), Given);

  // a unit under the new id, selected under it, and emptied by BACK
  const entt::entity Unit = Fixture.MakeUnit(Given);
  Fixture.Registry.emplace<SelectedComponent>(Unit, Given, 0u);
  REQUIRE(Fixture.Factory.SelectionOf(Given).size() == 1);
  Fixture.PressBack();
  Fixture.Factory.ApplyQueuedCommands();
  CHECK(Fixture.Factory.SelectionOf(Given).empty());
}

TEST_CASE("Selection clearing - BACK with nothing selected is harmless") {
  WheelFixture Fixture;
  REQUIRE_FALSE(Fixture.Wheel->HasSelection());

  CHECK_NOTHROW(Fixture.PressBack());
  CHECK_NOTHROW(Fixture.RoundTrip());
  CHECK_FALSE(Fixture.Wheel->HasSelection());
}

// ------------------------------------------------ hold-to-preview release

namespace {
// a wheel over a real globe, with one unit of its player's selected on tile 0
struct PreviewFixture {
  InputDevice Device{nullptr, InputDeviceType::KBM};
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, [this] {
                      SimulationLinks Links = NoRenderer.Links();
                      Links.World = &TestGlobe();
                      return Links;
                    }()};
  const Globe& G = TestGlobe();
  // the instance's inbox, which the simulation sends the wheel's results to
  EventBus InstanceBus;
  EventQueue InstanceInbox{&InstanceBus};

  int PlayerId;
  Player* Owner;
  InputTranslator* Translator;
  InteractionWheel* Wheel;
  entt::entity Unit;

  PreviewFixture() {
    RenderSystem::GetInstance().Init();
    PlayerId = NextThreadNumber();
    Owner = new Player(PlayerId);
    Translator = new InputTranslator(&Device, 800.f, 600.f, PlayerId,
                                     {800.f, 600.f});
    Wheel = new InteractionWheel(Translator, PlayerId, &Factory, Owner);
    InstanceBus.Subscribe<SelectionResultEvent>(
        [this](const SelectionResultEvent& Event) {
          Wheel->ApplySelectionResult(Event.Result);
        });
    Factory.LinkInbox->Enqueue(
        RegisterPlayerInboxEvent(PlayerId, &InstanceInbox));

    Unit = Factory.SpawnUnit(SpawnUnitCommand(
        "walker", "unit.gltf", "walker_ent", G.GetTileSurfacePosition(0),
        G.GetTileSurfaceNormal(0),
        {BiomeType::Ocean, BiomeType::Plains, BiomeType::Forest,
         BiomeType::Desert, BiomeType::Tundra, BiomeType::Mountain},
        100.f, 0.1f, 25.f, PlayerId, 0.3f));
    const Vec3 Normal = G.GetTileSurfaceNormal(0);
    Factory.CommandQueue->Enqueue(SelectAtCursorCommand(
        PlayerId, SimRay(G.GetTileSurfacePosition(0) + Normal, -Normal),
        false));
    RoundTrip();
  }

  ~PreviewFixture() {
    delete Wheel;
    delete Translator;
    delete Owner;
  }

  void InstanceFrame() { InstanceInbox.Dispatch(); }

  void RoundTrip() {
    InstanceFrame();
    Factory.ApplyQueuedCommands();
    InstanceFrame();
  }

  // what PlayerGeneralControl tells the wheel while the cursor is over Tile
  void HoverOver(uint32_t Tile) {
    GlobeRayHit Hit;
    Hit.DidHit = true;
    Hit.HitPoint = G.GetTileSurfacePosition(Tile);
    Hit.SurfaceNormal = G.GetTileSurfaceNormal(Tile);
    Hit.HitBiome = G.GetTile(Tile).GetBiome();
    Hit.TileID = Tile;
    Wheel->PreviewGround(Hit);
  }

  // the button coming back up, as PlayerGeneralControl::Update reports it
  void Release() {
    Wheel->SetPreviewActive(false);
    Wheel->CommitPathPreview();
    RoundTrip();
  }

  bool IsOrderedToMove() const {
    return Registry.all_of<PathRequestComponent>(Unit) ||
           !Registry.get<MovableComponent>(Unit).Path.empty();
  }
};
}  // namespace

TEST_CASE("Preview - a release after the cursor found ground sends the "
         "selection there") {
  PreviewFixture Fixture;
  REQUIRE(Fixture.Wheel->HasSelection());

  Fixture.Wheel->SetPreviewActive(true);
  Fixture.HoverOver(Fixture.G.GetTile(0).GetNeighbor(0));
  Fixture.Release();

  CHECK(Fixture.IsOrderedToMove());
}

TEST_CASE("Preview - a release that never found ground sends nobody "
         "anywhere") {
  PreviewFixture Fixture;
  REQUIRE(Fixture.Wheel->HasSelection());

  // held entirely over space: nothing under the cursor, ever
  Fixture.Wheel->SetPreviewActive(true);
  Fixture.Release();

  CHECK_FALSE(Fixture.IsOrderedToMove());
}

TEST_CASE("Preview - ground found by an earlier gesture doesn't carry into "
         "the next one") {
  PreviewFixture Fixture;
  Fixture.Wheel->SetPreviewActive(true);
  Fixture.HoverOver(Fixture.G.GetTile(0).GetNeighbor(0));
  Fixture.Release();
  Fixture.Registry.remove<PathRequestComponent>(Fixture.Unit);
  Fixture.Registry.get<MovableComponent>(Fixture.Unit).Path.clear();

  Fixture.Wheel->SetPreviewActive(true);
  Fixture.Release();

  CHECK_FALSE(Fixture.IsOrderedToMove());
}

TEST_CASE("Preview - letting go drops a route search still running") {
  PreviewFixture Fixture;
  Fixture.Wheel->SetPreviewActive(true);
  Fixture.HoverOver(Fixture.G.GetTile(0).GetNeighbor(0));
  Fixture.Factory.ApplyQueuedCommands();
  REQUIRE(Fixture.Registry.all_of<PathPreviewRequestComponent>(Fixture.Unit));

  Fixture.Wheel->SetPreviewActive(false);
  Fixture.Factory.ApplyQueuedCommands();

  CHECK_FALSE(
      Fixture.Registry.all_of<PathPreviewRequestComponent>(Fixture.Unit));
}
