// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <OGRE/Ogre.h>

#include <entt/entt.hpp>
#include <string>

#include "ECSHelper.h"
#include "ErrorReporter.h"
#include "OgreConversions.h"
#include "Player.h"
#include "RenderSystem.h"

// each unit's scene node, mesh and facing arrow live on the render side, in
// RenderSystem's own table keyed by the unit's entity. the world side holds no
// pointers to them: it names the unit in every event, and nothing is sent
// back.
//
// before that the render side answered with the pointers and the world side
// wrote them into components, and before that it wrote them itself through a
// reference into EnTT's storage - which swap-and-pop removal could aim at
// another unit's component, so a survivor ended up wearing a dead unit's
// scene node. these cover that history as well as the table itself

namespace {
const Vec3 kPosition(0.5f, 0.f, -5.f);
const Vec3 kSurfaceNormal(0.f, 1.f, 0.f);

// a registry of the test's own, so units can be destroyed at exactly the
// point each test needs
struct RenderFixture {
  entt::registry Registry;
  ErrorReporter Reporter;
  ECSHelper Factory{&Registry, &Reporter,
                    RenderSystem::GetInstance().LinksForSimulation()};
  Player Owner{1};

  // the render queue is one global shared by every test. these tests drain
  // it, so they start by dropping whatever earlier tests left on it, which
  // isn't theirs to run
  RenderFixture() {
    RenderSystem::GetInstance().Init();
    RenderSystem::GetInstance().RenderQueue->Reset();
  }
  ~RenderFixture() { RenderSystem::GetInstance().RenderQueue->Reset(); }

  // a whole unit, its render objects asked for but not yet made: the render
  // side only acts on them at Render(). the scene node is named
  // <Name>_node, so a test can look for it
  entt::entity Request(const std::string& Name) {
    return Factory.SpawnUnit(SpawnUnitCommand(
        Name + "_node", "Sphere.mesh", Name + "_ent", kPosition,
        kSurfaceNormal, &Owner, {BiomeType::Plains}, 100.f, 10.f, 5.f, 1,
        3.f));
  }

  // the same, but owned by a player the test chooses and with the scene node
  // named Name
  entt::entity RequestUnit(const std::string& Name, Player* UnitOwner) {
    return Factory.SpawnUnit(SpawnUnitCommand(
        Name, "Sphere.mesh", Name + "_ent", kPosition, kSurfaceNormal,
        UnitOwner, {BiomeType::Plains}, 100.f, 10.f, 5.f, 1, 3.f));
  }

  // a death the way the game does it, telling the render side as well
  void Destroy(entt::entity Unit) {
    Factory.CommandQueue->Enqueue(TryDestroyEntityEvent(Unit, 1));
    Factory.CommandQueue->Dispatch();
  }

  // one render frame
  void Render() { RenderSystem::GetInstance().RenderQueue->Dispatch(); }

  const UnitRenderObjects* Objects(entt::entity Unit) {
    return RenderSystem::GetInstance().GetUnitRenderObjects(Unit);
  }
};

bool SceneNodeExists(const UnitRenderObjects* AnyLiveUnit,
                     const std::string& Name) {
  return AnyLiveUnit->Node->getCreator()->hasSceneNode(Name);
}
}  // namespace

TEST_CASE("UnitRenderObjects - the render side keeps a unit's scene node and "
          "mesh under its entity") {
  RenderFixture F;

  const entt::entity Unit = F.Request("objects_table");
  F.Render();

  const UnitRenderObjects* Objects = F.Objects(Unit);
  REQUIRE(Objects != nullptr);
  REQUIRE(Objects->Node != nullptr);
  REQUIRE(Objects->Mesh != nullptr);
  CHECK(Objects->Node->getName() == "objects_table_node");
  CHECK(Objects->Mesh->getParentSceneNode() == Objects->Node);
}

TEST_CASE("UnitRenderObjects - a unit made after another unit died gets its "
          "own scene node and mesh, not the dead one's") {
  RenderFixture F;

  // created first so the survivor is the one EnTT moves into its slot
  const entt::entity Doomed = F.Request("objects_doomed");
  const entt::entity Survivor = F.Request("objects_survivor");

  F.Destroy(Doomed);
  F.Render();

  const UnitRenderObjects* Objects = F.Objects(Survivor);
  REQUIRE(Objects != nullptr);
  REQUIRE(Objects->Node != nullptr);
  REQUIRE(Objects->Mesh != nullptr);
  CHECK(Objects->Node->getName() == "objects_survivor_node");
  CHECK(Objects->Mesh->getName() == "objects_survivor_ent");
}

TEST_CASE("UnitRenderObjects - a unit that dies before its objects are made "
          "has them made and destroyed in the same frame") {
  RenderFixture F;

  const entt::entity Doomed = F.Request("objects_orphan");
  const entt::entity Witness = F.Request("objects_orphan_witness");

  // the death is queued behind the creation requests, so one render frame
  // handles both in order
  F.Destroy(Doomed);
  F.Render();

  REQUIRE(F.Objects(Witness) != nullptr);
  CHECK(F.Objects(Doomed) == nullptr);
  CHECK_FALSE(SceneNodeExists(F.Objects(Witness), "objects_orphan_node"));
}

TEST_CASE("UnitRenderObjects - a new unit given a dead unit's entity id gets "
          "its own objects") {
  RenderFixture F;

  const entt::entity Doomed = F.Request("objects_recycled_old");
  F.Destroy(Doomed);

  // EnTT hands the freed id straight back out, with its version bumped
  const entt::entity Reused = F.Request("objects_recycled_new");
  REQUIRE(entt::to_entity(Reused) == entt::to_entity(Doomed));
  REQUIRE(Reused != Doomed);

  F.Render();

  CHECK(F.Objects(Doomed) == nullptr);
  const UnitRenderObjects* Objects = F.Objects(Reused);
  REQUIRE(Objects != nullptr);
  REQUIRE(Objects->Node != nullptr);
  CHECK(Objects->Node->getName() == "objects_recycled_new_node");
}

// node names are labels only. a clash used to hand the second unit the first
// unit's node, so the first death destroyed it under the survivor
TEST_CASE("UnitRenderObjects - two units asking for the same node name each "
          "get a node of their own") {
  RenderFixture F;

  const entt::entity First = F.Request("objects_same_name");
  const entt::entity Second = F.Request("objects_same_name");
  F.Render();

  REQUIRE(F.Objects(First) != nullptr);
  REQUIRE(F.Objects(Second) != nullptr);
  CHECK(F.Objects(First)->Node != F.Objects(Second)->Node);
  CHECK(F.Objects(First)->Mesh != F.Objects(Second)->Mesh);

  F.Destroy(First);
  F.Render();
  REQUIRE(F.Objects(Second) != nullptr);
  CHECK(F.Objects(Second)->Node->isInSceneGraph());
}

// creation used to wait on the render side: ownership, orientation and the
// facing arrow each requeued themselves every frame until a reply arrived
TEST_CASE("UnitRenderObjects - a full unit is built in one pass, facing arrow "
          "included") {
  RenderFixture F;
  Player Owner(1);

  const entt::entity Unit = F.RequestUnit("objects_unit", &Owner);

  // everything on the world side, before the render side has done anything
  CHECK(F.Registry.all_of<OwnershipComponent, FacingArrowComponent,
                          TransformComponent>(Unit));

  F.Render();

  const UnitRenderObjects* Objects = F.Objects(Unit);
  REQUIRE(Objects != nullptr);
  REQUIRE(Objects->ArrowNode != nullptr);
  CHECK(Objects->ArrowObject != nullptr);
  CHECK(Objects->ArrowNode->getParentSceneNode() == Objects->Node);
}

TEST_CASE("UnitRenderObjects - a full unit that dies before it is drawn "
          "leaves nothing behind") {
  RenderFixture F;
  Player Owner(1);

  const entt::entity Doomed = F.RequestUnit("objects_unit_doomed", &Owner);
  const entt::entity Witness = F.Request("objects_unit_witness");

  F.Destroy(Doomed);
  F.Render();

  REQUIRE(F.Objects(Witness) != nullptr);
  CHECK(F.Objects(Doomed) == nullptr);
  CHECK_FALSE(SceneNodeExists(F.Objects(Witness), "objects_unit_doomed"));
}

// the destroy button. it used to destroy only the render side, leaving the
// entity in the registry pointing at the freed node and mesh - combat read
// them again the very next tick
TEST_CASE("UnitRenderObjects - destroying a unit removes it from the "
          "registry as well as its objects from the scene") {
  RenderFixture F;

  const entt::entity Doomed = F.Request("objects_destroyed");
  const entt::entity Witness = F.Request("objects_destroyed_witness");
  F.Render();
  REQUIRE(F.Objects(Doomed) != nullptr);

  F.Destroy(Doomed);
  CHECK_FALSE(F.Registry.valid(Doomed));

  F.Render();
  CHECK(F.Objects(Doomed) == nullptr);
  REQUIRE(F.Objects(Witness) != nullptr);
  CHECK_FALSE(SceneNodeExists(F.Objects(Witness), "objects_destroyed_node"));
  CHECK(SceneNodeExists(F.Objects(Witness), "objects_destroyed_witness_node"));
}

TEST_CASE("UnitRenderObjects - a position update addressed to a unit moves "
          "that unit's node") {
  RenderFixture F;

  const entt::entity Unit = F.Request("objects_moved");
  const entt::entity Other = F.Request("objects_unmoved");
  F.Render();

  const Vec3 Destination(3.f, 2.f, 1.f);
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(SetEntPositionEvent(Unit, Destination));
  RS.RenderQueue->Enqueue(SimTickEndedEvent{});
  F.Render();
  RS.PlaceUnitsBetweenTicks(1.f);

  CHECK(F.Objects(Unit)->Node->getPosition() == ToOgre(Destination));
  CHECK(F.Objects(Other)->Node->getPosition() == ToOgre(kPosition));
}

// the simulation ticks 20 times a second, so a node moved straight to each
// tick's position would jump. it is drawn between the last two ticks instead
TEST_CASE("UnitRenderObjects - a unit is drawn between where it stood the "
          "last two ticks") {
  RenderFixture F;
  RenderSystem& RS = RenderSystem::GetInstance();

  const entt::entity Unit = F.Request("objects_between");
  RS.RenderQueue->Enqueue(SimTickEndedEvent{});
  F.Render();

  const Vec3 Step = kPosition + Vec3(2.f, 0.f, 0.f);
  RS.RenderQueue->Enqueue(SetEntPositionEvent(Unit, Step));
  F.Render();

  // the tick that moved it hasn't ended, so it is drawn where it was
  RS.PlaceUnitsBetweenTicks(0.5f);
  CHECK(F.Objects(Unit)->Node->getPosition() == ToOgre(kPosition));

  RS.RenderQueue->Enqueue(SimTickEndedEvent{});
  F.Render();
  RS.PlaceUnitsBetweenTicks(0.f);
  CHECK(F.Objects(Unit)->Node->getPosition() == ToOgre(kPosition));
  RS.PlaceUnitsBetweenTicks(0.5f);
  CHECK(F.Objects(Unit)->Node->getPosition() ==
        ToOgre(kPosition + Vec3(1.f, 0.f, 0.f)));

  // a tick that says nothing about it leaves it standing at the step's end,
  // however far into the next tick the clock is
  RS.RenderQueue->Enqueue(SimTickEndedEvent{});
  F.Render();
  RS.PlaceUnitsBetweenTicks(0.25f);
  CHECK(F.Objects(Unit)->Node->getPosition() == ToOgre(Step));
}

TEST_CASE("UnitRenderObjects - a new unit is drawn where it was made, before "
          "any tick has ended") {
  RenderFixture F;
  RenderSystem& RS = RenderSystem::GetInstance();

  const entt::entity Unit = F.Request("objects_new_still");
  F.Render();
  RS.PlaceUnitsBetweenTicks(0.75f);

  CHECK(F.Objects(Unit)->Node->getPosition() == ToOgre(kPosition));
}

TEST_CASE("UnitRenderObjects - an event for a unit that has been destroyed "
          "does nothing") {
  RenderFixture F;

  const entt::entity Doomed = F.Request("objects_late_event");
  F.Render();
  F.Destroy(Doomed);

  // still queued from before the death, as an order issued the same frame
  // would be
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.RenderQueue->Enqueue(SetEntPositionEvent(Doomed, Vec3(1.f, 1.f, 1.f)));
  RS.RenderQueue->Enqueue(ChangeEntMaterialEvent(Doomed, "RED_UNIT"));
  RS.RenderQueue->Enqueue(ChangeFacingArrowVisibilityEvent(Doomed, true));
  CHECK_NOTHROW(F.Render());
  CHECK(F.Objects(Doomed) == nullptr);
}
