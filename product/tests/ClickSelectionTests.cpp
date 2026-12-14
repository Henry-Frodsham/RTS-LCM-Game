// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <entt/entt.hpp>
#include <variant>  // NOLINT(build/include_order)
#include <vector>  // NOLINT(build/include_order)

#include "DetachedRenderQueue.h"
#include "sim/ECSHelper.h"
#include "core/ErrorReporter.h"
#include "core/EventBus.h"
#include "core/EventQueue.h"
#include "sim/Globe.h"
#include "core/SimMath.h"
#include "sim/SimulationLinks.h"
#include "TestCamera.h"
#include "TestGlobe.h"
#include "TestPlayerInbox.h"
#include "sim/TraversalComponents.h"
#include "sim/UnitPicking.h"
#include "sim/WorldEvent.h"

// a click is a ray the simulation picks with (SelectAtCursorCommand): the
// first selectable entity it meets in front of the ground, or the ground.
// these cover what each outcome does to the player's selection, which the
// simulation holds, and what it reports back (SelectionResult). the box drag
// and BACK, the other two ways a selection changes, are at the end

namespace {
const std::vector<BiomeType> kEveryBiome = {
    BiomeType::Ocean,  BiomeType::Plains, BiomeType::Forest,
    BiomeType::Desert, BiomeType::Tundra, BiomeType::Mountain,
    BiomeType::Ice};  // NOLINT(whitespace/indent_namespace)

constexpr int kMe = 1;
constexpr int kRival = 2;

// a simulation with a real globe behind it and no renderer
struct ClickWorld {
  EventBus RenderBus;
  EventQueue RenderQueue{&RenderBus};
  entt::registry Registry;
  ErrorReporter Reporter;
  const Globe& G = TestGlobe();
  ECSHelper Factory{&Registry, &Reporter,
                    SimulationLinks{&RenderQueue, &TestGlobe()}};
  TestPlayerInbox MyInbox;
  TestPlayerInbox RivalInbox;

  ClickWorld() {
    MyInbox.RegisterWith(&Factory, kMe);
    RivalInbox.RegisterWith(&Factory, kRival);
  }

  // what has reached Player's inbox since this was last asked
  std::vector<SelectionResult> TakeResults(int Player) {
    return (Player == kMe ? MyInbox : RivalInbox).TakeSelectionResults();
  }

  entt::entity UnitOn(uint32_t Tile, int Owner) {
    return Factory.SpawnUnit(SpawnUnitCommand(
        "unit", "unit.gltf", "unit_ent", G.GetTileSurfacePosition(Tile),
        G.GetTileSurfaceNormal(Tile), kEveryBiome, 100.f, 0.1f, 25.f, Owner,
        0.3f));
  }

  entt::entity CityOn(uint32_t Tile, int Owner) {
    return Factory.SpawnCity(SpawnCityCommand(
        "city", "city.gltf", "city_ent", G.GetTileSurfacePosition(Tile),
        G.GetTileSurfaceNormal(Tile), kEveryBiome, 30, Owner));
  }

  // what a camera looking straight down at the tile sends
  SimRay StraightDownOnto(uint32_t Tile) const {
    const Vec3 Normal = G.GetTileSurfaceNormal(Tile);
    return SimRay(G.GetTileSurfacePosition(Tile) + Normal, -Normal);
  }

  // sends the command, applies it the way a tick does, and hands
  // back everything that came of it for Player. a click that orders the
  // selection to turn queues that order as a command of its own
  // (FaceTowardsCommand), carried out on the next apply, so that is run too
  std::vector<SelectionResult> Send(const SelectAtCursorCommand& Command,
                                    int Player = kMe) {
    Factory.LocalQueue->Enqueue(Command);
    Factory.ApplyQueuedCommands();
    Factory.ApplyQueuedCommands();
    return TakeResults(Player);
  }

  std::vector<SelectionResult> Click(uint32_t Tile, bool Additive = false) {
    return Send(SelectAtCursorCommand(kMe, StraightDownOnto(Tile), Additive));
  }

  std::vector<entt::entity> Selection() const {
    return Factory.SelectionOf(kMe);
  }

  // a tile next to Tile
  uint32_t Beside(uint32_t Tile, uint8_t Which = 0) const {
    return G.GetTile(Tile).GetNeighbor(Which);
  }
};

using Entities = std::vector<entt::entity>;
}  // namespace

// ------------------------------------------------------------ the click

TEST_CASE("Click - a click on one of your own units selects it") {
  ClickWorld World;
  const entt::entity Unit = World.UnitOn(0, kMe);

  const std::vector<SelectionResult> Results = World.Click(0);

  CHECK(World.Selection() == Entities{Unit});
  REQUIRE(World.Registry.all_of<SelectedComponent>(Unit));
  CHECK(World.Registry.get<SelectedComponent>(Unit).PlayerID == kMe);

  REQUIRE(Results.size() == 1);
  CHECK(Results[0].Selection == Entities{Unit});
  // it landed on a unit, not on open ground
  CHECK_FALSE(Results[0].Ground.DidHit);
}

TEST_CASE("Click - a city is picked the same way as a unit") {
  ClickWorld World;
  const entt::entity City = World.CityOn(0, kMe);

  World.Click(0);

  CHECK(World.Selection() == Entities{City});
}

TEST_CASE("Click - a second click on another unit replaces the selection, "
         "and with the add modifier joins it") {
  ClickWorld World;
  const uint32_t Second = World.Beside(0, 0);
  const uint32_t Third = World.Beside(0, 1);
  const entt::entity A = World.UnitOn(0, kMe);
  const entt::entity B = World.UnitOn(Second, kMe);
  const entt::entity C = World.UnitOn(Third, kMe);

  World.Click(0);
  World.Click(Second);
  CHECK(World.Selection() == Entities{B});
  CHECK_FALSE(World.Registry.all_of<SelectedComponent>(A));

  World.Click(Third, true);
  // the one selected first stays first, so it keeps leading the group
  CHECK(World.Selection() == Entities{B, C});
}

TEST_CASE("Click - with the add modifier, a click on a selected unit takes it "
         "back out") {
  ClickWorld World;
  const uint32_t Second = World.Beside(0);
  const entt::entity A = World.UnitOn(0, kMe);
  const entt::entity B = World.UnitOn(Second, kMe);
  World.Click(0);
  World.Click(Second, true);
  REQUIRE(World.Selection() == Entities{A, B});

  const std::vector<SelectionResult> Results = World.Click(0, true);

  CHECK(World.Selection() == Entities{B});
  CHECK_FALSE(World.Registry.all_of<SelectedComponent>(A));
  REQUIRE(Results.size() == 1);
  CHECK(Results[0].Selection == Entities{B});
}

TEST_CASE("Click - a click on open ground keeps the selection, turns it to "
         "face there, and reports where it landed") {
  ClickWorld World;
  const uint32_t Ground = World.Beside(0);
  const entt::entity Unit = World.UnitOn(0, kMe);
  World.Click(0);

  const std::vector<SelectionResult> Results = World.Click(Ground);

  CHECK(World.Selection() == Entities{Unit});

  // facing where the ray met the ground, along the unit's own surface
  const auto& Transform = World.Registry.get<TransformComponent>(Unit);
  REQUIRE(Results.size() == 1);
  REQUIRE(Results[0].Ground.DidHit);
  Vec3 Expected;
  REQUIRE(ComputeSurfaceFacing(Transform.Position, Results[0].Ground.HitPoint,
                               Transform.Up, &Expected));
  const Vec3 Forward = World.Registry.get<FacingComponent>(Unit).Forward;
  CHECK(Forward.Dot(Expected) == doctest::Approx(1.f));
  // and it is the tile that was clicked, for the wheel to build on
  CHECK(Results[0].Ground.TileID == Ground);
  CHECK(Results[0].Selection == Entities{Unit});
}

TEST_CASE("Click - a click on somebody else's unit keeps the selection and "
         "turns it to face that unit") {
  ClickWorld World;
  const uint32_t EnemyTile = World.Beside(0);
  const entt::entity Unit = World.UnitOn(0, kMe);
  const entt::entity Enemy = World.UnitOn(EnemyTile, kRival);
  World.Click(0);

  const std::vector<SelectionResult> Results = World.Click(EnemyTile);

  CHECK(World.Selection() == Entities{Unit});
  CHECK_FALSE(World.Registry.all_of<SelectedComponent>(Enemy));

  const auto& Transform = World.Registry.get<TransformComponent>(Unit);
  Vec3 TowardsEnemy;
  REQUIRE(ComputeSurfaceFacing(Transform.Position,
                               World.G.GetTileSurfacePosition(EnemyTile),
                               Transform.Up, &TowardsEnemy));
  const Vec3 Forward = World.Registry.get<FacingComponent>(Unit).Forward;
  CHECK(Forward.Dot(TowardsEnemy) > 0.999f);

  // the click landed on a unit, so the wheel isn't handed a place to build
  REQUIRE(Results.size() == 1);
  CHECK_FALSE(Results[0].Ground.DidHit);
}

TEST_CASE("Click - a face order leaves anything selected with nothing to "
         "turn alone") {
  ClickWorld World;
  const entt::entity City = World.CityOn(0, kMe);
  World.Click(0);

  CHECK_NOTHROW(World.Click(World.Beside(0)));
  CHECK(World.Selection() == Entities{City});
}

TEST_CASE("Click - a unit on the far side of the globe can't be picked "
         "through it") {
  ClickWorld World;
  const entt::entity Unit = World.UnitOn(0, kMe);

  // from outside the globe on the opposite side, straight through its middle
  // towards the unit: the ground comes first
  const Vec3 Normal = World.G.GetTileSurfaceNormal(0);
  const SimRay Through(-Normal * 3.f, Normal);
  const std::vector<SelectionResult> Results =
      World.Send(SelectAtCursorCommand(kMe, Through, false));

  CHECK(World.Selection().empty());
  CHECK_FALSE(World.Registry.all_of<SelectedComponent>(Unit));
  REQUIRE(Results.size() == 1);
  CHECK(Results[0].Ground.DidHit);
}

TEST_CASE("Click - each player hears only about their own clicks") {
  ClickWorld World;
  World.UnitOn(0, kMe);

  World.Click(0);

  CHECK(World.TakeResults(kRival).empty());
  // and each result is sent once
  CHECK(World.TakeResults(kMe).empty());
}

TEST_CASE("Click - one player's click never touches another's selection") {
  ClickWorld World;
  const uint32_t TheirTile = World.Beside(0);
  World.UnitOn(0, kMe);
  const entt::entity Theirs = World.UnitOn(TheirTile, kRival);
  World.Send(SelectAtCursorCommand(kRival, World.StraightDownOnto(TheirTile),
                                   false),
             kRival);
  REQUIRE(World.Factory.SelectionOf(kRival) == Entities{Theirs});

  World.Click(0);

  CHECK(World.Factory.SelectionOf(kRival) == Entities{Theirs});
}

// a selection is only ever this machine's (ECSHelper::LocalQueue), but the
// facing a click orders is everyone's: it goes out as a FaceTowardsCommand
// naming the units, on CommandQueue, which a match sends to every machine

TEST_CASE("Click - a click on the ground turns nothing itself: it queues one "
         "face order naming the selection") {
  ClickWorld World;
  const entt::entity Unit = World.UnitOn(0, kMe);
  World.Click(0);
  const Vec3 Before = World.Registry.get<FacingComponent>(Unit).Forward;

  World.Factory.LocalQueue->Enqueue(SelectAtCursorCommand(
      kMe, World.StraightDownOnto(World.Beside(0)), false));
  World.Factory.ApplyLocalCommands();

  CHECK(World.Registry.get<FacingComponent>(Unit).Forward == Before);
  const std::vector<QueuedCommand> Queued = World.Factory.CommandQueue->Take();
  REQUIRE_EQ(Queued.size(), 1);
  REQUIRE(std::holds_alternative<FaceTowardsCommand>(Queued[0].Command));
  const auto& Order = std::get<FaceTowardsCommand>(Queued[0].Command);
  CHECK_EQ(Order.PlayerId, kMe);
  CHECK(Order.Units == Entities{Unit});
}

TEST_CASE("Click - the face order turns the units it names, even once the "
         "selection has changed") {
  ClickWorld World;
  const entt::entity Unit = World.UnitOn(0, kMe);
  World.Click(0);
  const Vec3 Before = World.Registry.get<FacingComponent>(Unit).Forward;

  World.Factory.LocalQueue->Enqueue(SelectAtCursorCommand(
      kMe, World.StraightDownOnto(World.Beside(0)), false));
  World.Factory.ApplyLocalCommands();
  World.Factory.LocalQueue->Enqueue(ClearSelectionCommand(kMe));
  World.Factory.ApplyLocalCommands();
  REQUIRE(World.Selection().empty());

  World.Factory.ApplyQueuedCommands();
  CHECK_FALSE(World.Registry.get<FacingComponent>(Unit).Forward == Before);
}

TEST_CASE("Click - a face order leaves alone units that aren't the player's "
         "or no longer exist") {
  ClickWorld World;
  const entt::entity Theirs = World.UnitOn(0, kRival);
  const entt::entity Gone = World.UnitOn(World.Beside(0, 1), kMe);
  const Vec3 Before = World.Registry.get<FacingComponent>(Theirs).Forward;
  World.Factory.DestroyEntity(Gone);

  World.Factory.CommandQueue->Enqueue(FaceTowardsCommand(
      kMe, {Theirs, Gone},
      World.G.GetTileSurfacePosition(World.Beside(0))));
  World.Factory.ApplyQueuedCommands();

  CHECK(World.Registry.get<FacingComponent>(Theirs).Forward == Before);
}

TEST_CASE("Click - with nothing selected, a click on the ground orders "
         "nothing") {
  ClickWorld World;
  World.Factory.LocalQueue->Enqueue(
      SelectAtCursorCommand(kMe, World.StraightDownOnto(0), false));
  World.Factory.ApplyLocalCommands();
  CHECK(World.Factory.CommandQueue->Empty());
}

TEST_CASE("Click - another player's click on the ground doesn't turn your "
         "selected units") {
  ClickWorld World;
  const entt::entity Unit = World.UnitOn(0, kMe);
  World.Click(0);
  const Vec3 Before = World.Registry.get<FacingComponent>(Unit).Forward;

  World.Send(SelectAtCursorCommand(kRival,
                                   World.StraightDownOnto(World.Beside(0)),
                                   false),
             kRival);

  CHECK(World.Registry.get<FacingComponent>(Unit).Forward == Before);
}

TEST_CASE("Click - with no globe yet a unit can still be picked, and a click "
         "on nothing changes nothing") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());
  TestPlayerInbox MyInbox;
  MyInbox.RegisterWith(&Factory, kMe);
  const entt::entity Unit = Factory.SpawnUnit(SpawnUnitCommand(
      "unit", "unit.gltf", "unit_ent", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
      kEveryBiome, 100.f, 0.1f, 25.f, kMe, 0.3f));

  Factory.CommandQueue->Enqueue(SelectAtCursorCommand(
      kMe, SimRay(Vec3(0.f, 5.f, 0.f), -Vec3::UnitY()), false));
  Factory.ApplyQueuedCommands();
  CHECK(Factory.SelectionOf(kMe) == Entities{Unit});

  Factory.CommandQueue->Enqueue(SelectAtCursorCommand(
      kMe, SimRay(Vec3(3.f, 5.f, 0.f), -Vec3::UnitY()), false));
  Factory.ApplyQueuedCommands();
  CHECK(Factory.SelectionOf(kMe) == Entities{Unit});

  const std::vector<SelectionResult> Results = MyInbox.TakeSelectionResults();
  REQUIRE(Results.size() == 2);
  CHECK_FALSE(Results[1].Ground.DidHit);
}

// --------------------------------------------------- box drag and BACK

namespace {
// a simulation with no globe and units standing on a flat floor (y = 0) along
// the x axis, under a camera one unit up looking straight down. on screen,
// x runs the same way as the world's x, and the floor from x = -0.42 to 0.42
// fills the viewport's width
struct BoxWorld {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  const CameraSnapshot Camera = CameraLookingAt(
      Vec3(0.f, 1.f, 0.f), Vec3::Zero(), Vec3(0.f, 0.f, -1.f));
  TestPlayerInbox MyInbox;
  TestPlayerInbox RivalInbox;

  BoxWorld() {
    MyInbox.RegisterWith(&Factory, kMe);
    RivalInbox.RegisterWith(&Factory, kRival);
  }

  std::vector<SelectionResult> TakeResults(int Player) {
    return (Player == kMe ? MyInbox : RivalInbox).TakeSelectionResults();
  }

  entt::entity UnitAt(float X, int Owner = kMe) {
    return Factory.SpawnUnit(SpawnUnitCommand(
        "unit", "unit.gltf", "unit_ent", Vec3(X, 0.f, 0.f), Vec3::UnitY(),
        kEveryBiome, 100.f, 0.1f, 25.f, Owner,
        0.3f));
  }

  std::vector<SelectionResult> Box(float X0, float Y0, float X1, float Y1,
                                   bool Additive = false) {
    Factory.CommandQueue->Enqueue(
        SelectInBoxCommand(kMe, Camera, X0, Y0, X1, Y1, Additive));
    Factory.ApplyQueuedCommands();
    return TakeResults(kMe);
  }

  // thirds of the screen, each around one of the units placed at -0.3, 0
  // and 0.3
  std::vector<SelectionResult> LeftBox(bool Additive = false) {
    return Box(0.f, 0.f, 0.3f, 1.f, Additive);
  }
  std::vector<SelectionResult> MiddleBox(bool Additive = false) {
    return Box(0.4f, 0.f, 0.6f, 1.f, Additive);
  }
  std::vector<SelectionResult> RightBox(bool Additive = false) {
    return Box(0.7f, 0.f, 1.f, 1.f, Additive);
  }

  std::vector<entt::entity> Selection() const {
    return Factory.SelectionOf(kMe);
  }
};
}  // namespace

TEST_CASE("Box select - keeps only the player's own units, in entity order") {
  BoxWorld World;
  const entt::entity Mine = World.UnitAt(0.f);
  const entt::entity Theirs = World.UnitAt(0.3f, kRival);
  const entt::entity AlsoMine = World.UnitAt(-0.3f);

  const std::vector<SelectionResult> Results =
      World.Box(0.f, 0.f, 1.f, 1.f);

  CHECK(World.Selection() == Entities{Mine, AlsoMine});
  CHECK_FALSE(World.Registry.all_of<SelectedComponent>(Theirs));
  REQUIRE(Results.size() == 1);
  CHECK(Results[0].Selection == Entities{Mine, AlsoMine});
  CHECK_FALSE(Results[0].Ground.DidHit);
}

TEST_CASE("Box select - takes only what is inside the rectangle") {
  BoxWorld World;
  const entt::entity Left = World.UnitAt(-0.3f);
  const entt::entity Middle = World.UnitAt(0.f);
  const entt::entity Right = World.UnitAt(0.3f);

  World.LeftBox();
  CHECK(World.Selection() == Entities{Left});
  World.MiddleBox();
  CHECK(World.Selection() == Entities{Middle});
  World.RightBox();
  CHECK(World.Selection() == Entities{Right});
}

TEST_CASE("Box select - the corners can be given in any order") {
  BoxWorld World;
  const entt::entity Left = World.UnitAt(-0.3f);
  World.UnitAt(0.3f);

  World.Box(0.3f, 1.f, 0.f, 0.f);

  CHECK(World.Selection() == Entities{Left});
}

TEST_CASE("Box select - replaces the selection, or with the add modifier "
         "adds to it without reordering what was there") {
  BoxWorld World;
  const entt::entity A = World.UnitAt(-0.3f);
  const entt::entity B = World.UnitAt(0.f);
  const entt::entity C = World.UnitAt(0.3f);

  World.MiddleBox();
  World.Box(0.f, 0.f, 0.6f, 1.f, true);  // A and B, B already in
  CHECK(World.Selection() == Entities{B, A});

  World.RightBox();
  CHECK(World.Selection() == Entities{C});
}

TEST_CASE("Box select - a box around none of the player's units, without the "
         "add modifier, selects nothing") {
  BoxWorld World;
  World.UnitAt(0.f);
  World.UnitAt(0.3f);
  World.MiddleBox();
  REQUIRE_FALSE(World.Selection().empty());

  // between the units at 0 and 0.3
  const std::vector<SelectionResult> Results =
      World.Box(0.6f, 0.f, 0.65f, 1.f);

  CHECK(World.Selection().empty());
  REQUIRE(Results.size() == 1);
  CHECK(Results[0].Selection.empty());
}

TEST_CASE("Box select - a unit the edge of the box passes through is in it, "
         "one just clear of the edge is not") {
  BoxWorld World;
  // 0.0125 wide either side of x = 0, so the edge at 0.51 cuts through it
  // (x = 0.008 on the floor) and the edge at 0.52 misses it (x = 0.017)
  const entt::entity Unit = World.UnitAt(0.f);

  World.Box(0.51f, 0.4f, 0.6f, 0.6f);
  CHECK(World.Selection() == Entities{Unit});

  World.Box(0.52f, 0.4f, 0.6f, 0.6f);
  CHECK(World.Selection().empty());
}

TEST_CASE("Box select - a box dragged straight across the screen takes only "
         "what it passes over, not the whole row") {
  BoxWorld World;
  World.UnitAt(-0.3f);
  const entt::entity Middle = World.UnitAt(0.f);
  World.UnitAt(0.3f);

  // no height at all: the corners share a row. its top and bottom are the
  // same plane, and its sides used to be no planes at all
  World.Box(0.4f, 0.5f, 0.6f, 0.5f);

  CHECK(World.Selection() == Entities{Middle});
}

TEST_CASE("Box select - a box dragged out and back to where it started takes "
         "only what is under that point") {
  BoxWorld World;
  World.UnitAt(-0.3f);
  const entt::entity Middle = World.UnitAt(0.f);
  World.UnitAt(0.3f);

  // no area at all, which used to leave only the near plane and take every
  // unit in front of the camera
  World.Box(0.5f, 0.5f, 0.5f, 0.5f);

  CHECK(World.Selection() == Entities{Middle});
}

TEST_CASE("Box select - a unit on the far side of the globe is not picked "
         "through it") {
  ClickWorld World;
  const Vec3 NearSide = World.G.GetTileSurfacePosition(0);
  const uint32_t FarTile = World.G.FindTileAt(-NearSide);
  const entt::entity Near = World.UnitOn(0, kMe);
  const entt::entity Far = World.UnitOn(FarTile, kMe);

  // far enough out that the whole globe is on screen
  const Vec3 Up = World.G.GetTileSurfaceNormal(0);
  const CameraSnapshot Camera =
      CameraLookingAt(Up * (World.G.GetRadius() * 4.f), Vec3::Zero(),
                      Up.Perpendicular());
  const ScreenBoxVolume Everything = Camera.BoxVolume(0.f, 0.f, 1.f, 1.f);

  // the box itself carries on through the planet and takes the far unit in
  const TransformComponent& FarTransform =
      World.Registry.get<TransformComponent>(Far);
  REQUIRE(UprightCylinderTouchesVolume(Everything, FarTransform.Position,
                                       FarTransform.Up, 0.0125f, 0.1f));

  World.Factory.CommandQueue->Enqueue(
      SelectInBoxCommand(kMe, Camera, 0.f, 0.f, 1.f, 1.f, false));
  World.Factory.ApplyQueuedCommands();

  CHECK(World.Selection() == Entities{Near});
}

TEST_CASE("BACK - empties the selection and says so") {
  ClickWorld World;
  const entt::entity A = World.UnitOn(0, kMe);
  const entt::entity B = World.UnitOn(World.Beside(0), kMe);
  World.Click(0);
  World.Click(World.Beside(0), true);
  World.TakeResults(kMe);

  World.Factory.CommandQueue->Enqueue(ClearSelectionCommand(kMe));
  World.Factory.ApplyQueuedCommands();

  CHECK(World.Selection().empty());
  CHECK_FALSE(World.Registry.all_of<SelectedComponent>(A));
  CHECK_FALSE(World.Registry.all_of<SelectedComponent>(B));
  const std::vector<SelectionResult> Results =
      World.TakeResults(kMe);
  REQUIRE(Results.size() == 1);
  CHECK(Results[0].Selection.empty());
}

// ------------------------------------------------------------- deaths

// a unit that dies while selected is reported, so the player's copy of the
// selection never has to check its handles against the registry from its own
// thread (see ECSHelper::DestroyEntity). combat deaths come the same way; see
// WorldManagerCombatTests.cpp

TEST_CASE("Deaths - destroying a selected unit tells its player the "
         "selection without it") {
  BoxWorld World;
  const entt::entity Doomed = World.UnitAt(-0.3f);
  const entt::entity Survivor = World.UnitAt(0.f);
  World.Box(0.f, 0.f, 0.6f, 1.f);
  REQUIRE(World.Selection() == Entities{Doomed, Survivor});

  World.Factory.CommandQueue->Enqueue(DestroyEntityCommand(Doomed, kMe));
  World.Factory.ApplyQueuedCommands();

  CHECK_FALSE(World.Registry.valid(Doomed));
  CHECK(World.Selection() == Entities{Survivor});
  const std::vector<SelectionResult> Results =
      World.TakeResults(kMe);
  REQUIRE(Results.size() == 1);
  CHECK(Results[0].Selection == Entities{Survivor});
  CHECK_FALSE(Results[0].Ground.DidHit);
}

TEST_CASE("Deaths - a player can't order somebody else's unit destroyed") {
  BoxWorld World;
  const entt::entity Mine = World.UnitAt(0.f);

  World.Factory.CommandQueue->Enqueue(DestroyEntityCommand(Mine, kRival));
  World.Factory.ApplyQueuedCommands();

  CHECK(World.Registry.valid(Mine));
}

TEST_CASE("Deaths - the last selected unit dying leaves an empty "
         "selection") {
  BoxWorld World;
  const entt::entity Unit = World.UnitAt(0.f);
  World.MiddleBox();

  World.Factory.DestroyEntity(Unit);

  const std::vector<SelectionResult> Results =
      World.TakeResults(kMe);
  REQUIRE(Results.size() == 1);
  CHECK(Results[0].Selection.empty());
}

TEST_CASE("Deaths - a unit nobody had selected dies without a word to "
         "anyone") {
  BoxWorld World;
  const entt::entity Selected = World.UnitAt(-0.3f);
  const entt::entity Unselected = World.UnitAt(0.3f);
  World.LeftBox();
  World.TakeResults(kMe);

  World.Factory.DestroyEntity(Unselected);

  CHECK(World.TakeResults(kMe).empty());
  CHECK(World.TakeResults(kRival).empty());
  CHECK(World.Selection() == Entities{Selected});
}

TEST_CASE("Deaths - only the player who had the unit selected hears of "
         "it") {
  BoxWorld World;
  const entt::entity Mine = World.UnitAt(-0.3f);
  const entt::entity Theirs = World.UnitAt(0.3f, kRival);
  World.LeftBox();
  World.Factory.CommandQueue->Enqueue(SelectInBoxCommand(
      kRival, World.Camera, 0.7f, 0.f, 1.f, 1.f, false));
  World.Factory.ApplyQueuedCommands();
  World.TakeResults(kMe);
  World.TakeResults(kRival);

  World.Factory.DestroyEntity(Theirs);

  CHECK(World.TakeResults(kMe).empty());
  const std::vector<SelectionResult> RivalResults =
      World.TakeResults(kRival);
  REQUIRE(RivalResults.size() == 1);
  CHECK(RivalResults[0].Selection.empty());
  CHECK(World.Selection() == Entities{Mine});
}

// ---------------------------------------------------- facing an enemy

TEST_CASE("Click - a click on somebody else's unit turns the selection to "
         "face it even where the ray meets no ground") {
  BoxWorld World;  // no globe, so no ground to meet
  const entt::entity Mine = World.UnitAt(-0.3f);
  const entt::entity Theirs = World.UnitAt(0.3f, kRival);
  World.LeftBox();
  REQUIRE(World.Selection() == Entities{Mine});

  World.Factory.CommandQueue->Enqueue(SelectAtCursorCommand(
      kMe, SimRay(Vec3(0.3f, 1.f, 0.f), -Vec3::UnitY()), false));
  World.Factory.ApplyQueuedCommands();
  // the face order the click gave, which every machine of a match carries
  // out, on the next apply
  World.Factory.ApplyQueuedCommands();

  CHECK(World.Selection() == Entities{Mine});
  CHECK_FALSE(World.Registry.all_of<SelectedComponent>(Theirs));
  const Vec3 Forward = World.Registry.get<FacingComponent>(Mine).Forward;
  CHECK(Forward.Dot(Vec3::UnitX()) == doctest::Approx(1.f));
}

// ---------------------------------------------------- held results

// a player's results go to their instance's inbox (InstanceInboxEvent.h).
// one whose instance doesn't exist yet has them held by the simulation until
// it does

TEST_CASE("Results - a player with no inbox yet is sent what was held for "
         "them, in order, once it is registered") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  const entt::entity Unit = Factory.SpawnUnit(SpawnUnitCommand(
      "unit", "unit.gltf", "unit_ent", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
      kEveryBiome, 100.f, 0.1f, 25.f, kMe, 0.3f));
  Factory.CommandQueue->Enqueue(SelectAtCursorCommand(
      kMe, SimRay(Vec3(0.f, 5.f, 0.f), -Vec3::UnitY()), false));
  Factory.CommandQueue->Enqueue(ClearSelectionCommand(kMe));
  Factory.ApplyQueuedCommands();

  TestPlayerInbox MyInbox;
  const std::vector<SelectionResult> Results =
      MyInbox.RegisterWith(&Factory, kMe);
  REQUIRE_EQ(Results.size(), 2);
  CHECK(Results[0].Selection == Entities{Unit});
  CHECK(Results[1].Selection.empty());
  // sent once: nothing is held for them any more, so registering again only
  // brings the greeting every new inbox gets, their selection as it stands
  const std::vector<SelectionResult> Again =
      MyInbox.RegisterWith(&Factory, kMe);
  REQUIRE_EQ(Again.size(), 1);
  CHECK(Again[0].Selection.empty());
}

TEST_CASE("Results - a player with no inbox doesn't make them pile up "
         "without end: the newest 32 are kept") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  Factory.SpawnUnit(SpawnUnitCommand(
      "unit", "unit.gltf", "unit_ent", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
      kEveryBiome, 100.f, 0.1f, 25.f, kMe, 0.3f));
  // 99 clicks on the unit, then one on nothing: the last result is the
  // only one with an empty selection
  for (int i = 0; i < 99; ++i) {
    Factory.CommandQueue->Enqueue(SelectAtCursorCommand(
        kMe, SimRay(Vec3(0.f, 5.f, 0.f), -Vec3::UnitY()), false));
  }
  Factory.CommandQueue->Enqueue(ClearSelectionCommand(kMe));
  Factory.ApplyQueuedCommands();

  TestPlayerInbox MyInbox;
  const std::vector<SelectionResult> Results =
      MyInbox.RegisterWith(&Factory, kMe);
  CHECK_EQ(Results.size(), 32);
  CHECK(Results.back().Selection.empty());
  CHECK_FALSE(Results.front().Selection.empty());
}

TEST_CASE("Results - a player whose inbox is taken away is held for again, "
         "and nothing goes to the old inbox") {
  BoxWorld World;
  World.UnitAt(0.f);
  World.Factory.LinkInbox->Enqueue(RegisterPlayerInboxEvent(kMe, nullptr));

  World.Factory.CommandQueue->Enqueue(
      SelectInBoxCommand(kMe, World.Camera, 0.4f, 0.f, 0.6f, 1.f, false));
  World.Factory.ApplyQueuedCommands();
  CHECK(World.TakeResults(kMe).empty());

  TestPlayerInbox Replacement;
  CHECK_EQ(Replacement.RegisterWith(&World.Factory, kMe).size(), 1);
  CHECK(World.TakeResults(kMe).empty());
}

TEST_CASE("Results - an inbox registered on the link inbox only counts from "
         "the next ApplyQueuedCommands") {
  BoxWorld World;
  World.UnitAt(0.f);
  TestPlayerInbox Late;
  World.Factory.LinkInbox->Enqueue(
      RegisterPlayerInboxEvent(kMe, Late.Inbox()));

  // applied directly, as code on the world thread does, before the link
  // inbox is dispatched: the old inbox still gets it
  World.Factory.Apply(
      SelectInBoxCommand(kMe, World.Camera, 0.4f, 0.f, 0.6f, 1.f, false));
  CHECK_EQ(World.TakeResults(kMe).size(), 1);
  CHECK(Late.TakeSelectionResults().empty());

  // registering it greets it with the selection as it stands, and from then
  // on it has everything
  World.Factory.ApplyQueuedCommands();
  World.Factory.Apply(ClearSelectionCommand(kMe));
  const std::vector<SelectionResult> LateResults = Late.TakeSelectionResults();
  REQUIRE_EQ(LateResults.size(), 2);
  CHECK_EQ(LateResults[0].Selection.size(), 1);
  CHECK(LateResults[1].Selection.empty());
  CHECK(World.TakeResults(kMe).empty());
}
