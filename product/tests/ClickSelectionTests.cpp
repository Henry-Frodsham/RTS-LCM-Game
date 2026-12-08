// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <entt/entt.hpp>
#include <vector>  // NOLINT(build/include_order)

#include "DetachedRenderQueue.h"
#include "ECSHelper.h"
#include "ErrorReporter.h"
#include "EventBus.h"
#include "EventQueue.h"
#include "Globe.h"
#include "Player.h"
#include "SimMath.h"
#include "SimulationLinks.h"
#include "TestGlobe.h"
#include "TraversalComponents.h"
#include "WorldEvent.h"

// a click is a ray the simulation picks with (SelectAtCursorCommand): the
// first selectable entity it meets in front of the ground, or the ground.
// these cover what each outcome does to the player's selection, which the
// simulation holds, and what it reports back (SelectionResult). the box drag
// and BACK, the other two ways a selection changes, are at the end

namespace {
const std::vector<BiomeType> kEveryBiome = {
    BiomeType::Ocean,  BiomeType::Plains, BiomeType::Forest,
    BiomeType::Desert, BiomeType::Tundra, BiomeType::Mountain};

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
                    SimulationLinks{&RenderQueue, [] { return &TestGlobe(); }}};
  Player Me{kMe};
  Player Rival{kRival};

  entt::entity UnitOn(uint32_t Tile, int Owner) {
    return Factory.SpawnUnit(SpawnUnitCommand(
        "unit", "unit.mesh", "unit_ent", G.GetTileSurfacePosition(Tile),
        G.GetTileSurfaceNormal(Tile), Owner == kMe ? &Me : &Rival,
        kEveryBiome, 100.f, 0.1f, 25.f, Owner, 0.3f));
  }

  entt::entity CityOn(uint32_t Tile, int Owner) {
    return Factory.SpawnCity(SpawnCityCommand(
        "city", "city.mesh", "city_ent", G.GetTileSurfacePosition(Tile),
        G.GetTileSurfaceNormal(Tile), Owner == kMe ? &Me : &Rival,
        kEveryBiome, 30, Owner));
  }

  // what a camera looking straight down at the tile sends
  SimRay StraightDownOnto(uint32_t Tile) const {
    const Vec3 Normal = G.GetTileSurfaceNormal(Tile);
    return SimRay(G.GetTileSurfacePosition(Tile) + Normal, -Normal);
  }

  // sends the command, runs it the way WorldManager::update does, and hands
  // back everything that came of it for Player
  std::vector<SelectionResult> Send(const SelectAtCursorCommand& Command,
                                    int Player = kMe) {
    Factory.FactoryQueue->Enqueue(Command);
    Factory.FactoryQueue->Dispatch();
    return Factory.TakeSelectionResults(Player);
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
         "turns it to face the ground behind that unit") {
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

  CHECK(World.Factory.TakeSelectionResults(kRival).empty());
  // and taking empties the mailbox
  CHECK(World.Factory.TakeSelectionResults(kMe).empty());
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
  Player Me(kMe);
  const entt::entity Unit = Factory.SpawnUnit(SpawnUnitCommand(
      "unit", "unit.mesh", "unit_ent", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
      &Me, kEveryBiome, 100.f, 0.1f, 25.f, kMe, 0.3f));

  Factory.FactoryQueue->Enqueue(SelectAtCursorCommand(
      kMe, SimRay(Vec3(0.f, 5.f, 0.f), -Vec3::UnitY()), false));
  Factory.FactoryQueue->Dispatch();
  CHECK(Factory.SelectionOf(kMe) == Entities{Unit});

  Factory.FactoryQueue->Enqueue(SelectAtCursorCommand(
      kMe, SimRay(Vec3(3.f, 5.f, 0.f), -Vec3::UnitY()), false));
  Factory.FactoryQueue->Dispatch();
  CHECK(Factory.SelectionOf(kMe) == Entities{Unit});

  const std::vector<SelectionResult> Results =
      Factory.TakeSelectionResults(kMe);
  REQUIRE(Results.size() == 2);
  CHECK_FALSE(Results[1].Ground.DidHit);
}

// --------------------------------------------------- box drag and BACK

TEST_CASE("Box select - keeps only the player's own units, in entity order") {
  ClickWorld World;
  const entt::entity Mine = World.UnitOn(0, kMe);
  const entt::entity Theirs = World.UnitOn(World.Beside(0, 0), kRival);
  const entt::entity AlsoMine = World.UnitOn(World.Beside(0, 1), kMe);

  World.Factory.FactoryQueue->Enqueue(
      SelectUnitsCommand(kMe, {AlsoMine, Theirs, Mine}, false));
  World.Factory.FactoryQueue->Dispatch();

  CHECK(World.Selection() == Entities{Mine, AlsoMine});
  CHECK_FALSE(World.Registry.all_of<SelectedComponent>(Theirs));
  const std::vector<SelectionResult> Results =
      World.Factory.TakeSelectionResults(kMe);
  REQUIRE(Results.size() == 1);
  CHECK(Results[0].Selection == Entities{Mine, AlsoMine});
}

TEST_CASE("Box select - replaces the selection, or with the add modifier "
         "adds to it without reordering what was there") {
  ClickWorld World;
  const entt::entity A = World.UnitOn(0, kMe);
  const entt::entity B = World.UnitOn(World.Beside(0, 0), kMe);
  const entt::entity C = World.UnitOn(World.Beside(0, 1), kMe);
  World.Click(World.Beside(0, 0));  // B

  World.Factory.FactoryQueue->Enqueue(SelectUnitsCommand(kMe, {A, B}, true));
  World.Factory.FactoryQueue->Dispatch();
  CHECK(World.Selection() == Entities{B, A});

  World.Factory.FactoryQueue->Enqueue(SelectUnitsCommand(kMe, {C}, false));
  World.Factory.FactoryQueue->Dispatch();
  CHECK(World.Selection() == Entities{C});
}

TEST_CASE("Box select - an empty box without the add modifier selects "
         "nothing") {
  ClickWorld World;
  World.UnitOn(0, kMe);
  World.Click(0);

  World.Factory.FactoryQueue->Enqueue(SelectUnitsCommand(kMe, {}, false));
  World.Factory.FactoryQueue->Dispatch();

  CHECK(World.Selection().empty());
}

TEST_CASE("Box select - a destroyed unit in the box is skipped") {
  ClickWorld World;
  const entt::entity Unit = World.UnitOn(0, kMe);
  World.Registry.destroy(Unit);

  World.Factory.FactoryQueue->Enqueue(SelectUnitsCommand(kMe, {Unit}, false));
  CHECK_NOTHROW(World.Factory.FactoryQueue->Dispatch());
  CHECK(World.Selection().empty());
}

TEST_CASE("BACK - empties the selection and says so") {
  ClickWorld World;
  const entt::entity A = World.UnitOn(0, kMe);
  const entt::entity B = World.UnitOn(World.Beside(0), kMe);
  World.Click(0);
  World.Click(World.Beside(0), true);
  World.Factory.TakeSelectionResults(kMe);

  World.Factory.FactoryQueue->Enqueue(ClearSelectionCommand(kMe));
  World.Factory.FactoryQueue->Dispatch();

  CHECK(World.Selection().empty());
  CHECK_FALSE(World.Registry.all_of<SelectedComponent>(A));
  CHECK_FALSE(World.Registry.all_of<SelectedComponent>(B));
  const std::vector<SelectionResult> Results =
      World.Factory.TakeSelectionResults(kMe);
  REQUIRE(Results.size() == 1);
  CHECK(Results[0].Selection.empty());
}
