// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>

#include <entt/entt.hpp>

#include "sim/ECSHelper.h"
#include "core/ErrorReporter.h"
#include "render/RenderSystem.h"

// each unit's render objects (its mesh, where it is drawn and its facing
// arrow) live on the render side, in RenderSystem's own table keyed by the
// unit's entity. the world side holds no
// pointers to them: it names the unit in every event, and nothing is sent
// back.
//
// before that the render side answered with the pointers and the world side
// wrote them into components, and before that it wrote them itself through a
// reference into EnTT's storage - which swap-and-pop removal could aim at
// another unit's component, so a survivor ended up wearing a dead unit's
// scene node. these cover that history as well as the table itself. the
// table is the only place a unit is drawn from, so a unit missing from it is
// not on screen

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

  // the render queue is one global shared by every test. these tests drain
  // it, so they start by dropping whatever earlier tests left on it, which
  // isn't theirs to run
  RenderFixture() {
    RenderSystem::GetInstance().Init();
    RenderSystem::GetInstance().RenderQueue->Reset();
  }
  ~RenderFixture() { RenderSystem::GetInstance().RenderQueue->Reset(); }

  // a whole unit, its render objects asked for but not yet made: the render
  // side only acts on them at Render(). they are labelled <Name>_node, so a
  // test can tell them apart
  entt::entity Request(const std::string& Name) {
    return Factory.SpawnUnit(SpawnUnitCommand(
        Name + "_node", "unit.gltf", Name + "_ent", kPosition,
        kSurfaceNormal, {BiomeType::Plains}, 100.f, 10.f, 5.f, 1,
        3.f));
  }

  // the same, but labelled Name
  entt::entity RequestUnit(const std::string& Name) {
    return Factory.SpawnUnit(SpawnUnitCommand(
        Name, "unit.gltf", Name + "_ent", kPosition, kSurfaceNormal,
        {BiomeType::Plains}, 100.f, 10.f, 5.f, 1, 3.f));
  }

  // a death the way the game does it, telling the render side as well
  void Destroy(entt::entity Unit) {
    Factory.CommandQueue->Enqueue(DestroyEntityCommand(Unit, 1));
    Factory.ApplyQueuedCommands();
  }

  // one render frame
  void Render() { RenderSystem::GetInstance().RenderQueue->Dispatch(); }

  const UnitRenderObjects* Objects(entt::entity Unit) {
    return RenderSystem::GetInstance().GetUnitRenderObjects(Unit);
  }
};
}  // namespace

TEST_CASE("UnitRenderObjects - the render side keeps a unit's objects and "
          "mesh under its entity") {
  RenderFixture F;

  const entt::entity Unit = F.Request("objects_table");
  F.Render();

  const UnitRenderObjects* Objects = F.Objects(Unit);
  REQUIRE(Objects != nullptr);
  REQUIRE(Objects->HasMesh());
  CHECK_EQ(Objects->NodeName, "objects_table_node");
  CHECK_EQ(Objects->MeshName, "unit.gltf");
  // the unit's owner and colour, which the unit shader is handed
  CHECK(Objects->OwnerId == 1.f);
  CHECK_EQ(Objects->Material, "WHITE");
  // and its top, which the health bar and the facing arrow are placed by
  CHECK(Objects->MeshTop == doctest::Approx(0.1f));
}

TEST_CASE("UnitRenderObjects - a unit made after another unit died gets its "
          "own objects and mesh, not the dead one's") {
  RenderFixture F;

  // created first so the survivor is the one EnTT moves into its slot
  const entt::entity Doomed = F.Request("objects_doomed");
  const entt::entity Survivor = F.Request("objects_survivor");

  F.Destroy(Doomed);
  F.Render();

  const UnitRenderObjects* Objects = F.Objects(Survivor);
  REQUIRE(Objects != nullptr);
  REQUIRE(Objects->HasMesh());
  CHECK_EQ(Objects->NodeName, "objects_survivor_node");
  CHECK_EQ(Objects->MeshLabel, "objects_survivor_ent");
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
  CHECK_EQ(Objects->NodeName, "objects_recycled_new_node");
}

// names are labels only. a clash used to hand the second unit the first
// unit's scene node, so the first death destroyed it under the survivor
TEST_CASE("UnitRenderObjects - two units asking for the same name each get "
          "objects of their own") {
  RenderFixture F;

  const entt::entity First = F.Request("objects_same_name");
  const entt::entity Second = F.Request("objects_same_name");
  F.Render();

  REQUIRE(F.Objects(First) != nullptr);
  REQUIRE(F.Objects(Second) != nullptr);
  CHECK(F.Objects(First) != F.Objects(Second));

  F.Destroy(First);
  F.Render();
  CHECK(F.Objects(First) == nullptr);
  REQUIRE(F.Objects(Second) != nullptr);
  CHECK(F.Objects(Second)->HasMesh());
}

// creation used to wait on the render side: ownership, orientation and the
// facing arrow each requeued themselves every frame until a reply arrived
TEST_CASE("UnitRenderObjects - a full unit is built in one pass, facing arrow "
          "included") {
  RenderFixture F;

  const entt::entity Unit = F.RequestUnit("objects_unit");

  // everything on the world side, before the render side has done anything
  CHECK(F.Registry.all_of<OwnershipComponent, FacingArrowComponent,
                          TransformComponent>(Unit));

  F.Render();

  const UnitRenderObjects* Objects = F.Objects(Unit);
  REQUIRE(Objects != nullptr);
  CHECK(Objects->HasArrow);
  CHECK_FALSE(Objects->Arrow.Triangles.empty());
}

TEST_CASE("UnitRenderObjects - a full unit that dies before it is drawn "
          "leaves nothing behind") {
  RenderFixture F;

  const entt::entity Doomed = F.RequestUnit("objects_unit_doomed");
  const entt::entity Witness = F.Request("objects_unit_witness");

  F.Destroy(Doomed);
  F.Render();

  REQUIRE(F.Objects(Witness) != nullptr);
  CHECK(F.Objects(Doomed) == nullptr);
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
  CHECK_EQ(F.Objects(Witness)->NodeName, "objects_destroyed_witness_node");
}

TEST_CASE("UnitRenderObjects - a position update addressed to a unit moves "
          "that unit") {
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

  CHECK(F.Objects(Unit)->Position == Destination);
  CHECK(F.Objects(Other)->Position == kPosition);
}

// the simulation ticks 20 times a second, so a unit moved straight to each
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
  CHECK(F.Objects(Unit)->Position == kPosition);

  RS.RenderQueue->Enqueue(SimTickEndedEvent{});
  F.Render();
  RS.PlaceUnitsBetweenTicks(0.f);
  CHECK(F.Objects(Unit)->Position == kPosition);
  RS.PlaceUnitsBetweenTicks(0.5f);
  CHECK(F.Objects(Unit)->Position == kPosition + Vec3(1.f, 0.f, 0.f));

  // a tick that says nothing about it leaves it standing at the step's end,
  // however far into the next tick the clock is
  RS.RenderQueue->Enqueue(SimTickEndedEvent{});
  F.Render();
  RS.PlaceUnitsBetweenTicks(0.25f);
  CHECK(F.Objects(Unit)->Position == Step);
}

TEST_CASE("UnitRenderObjects - a new unit is drawn where it was made, before "
          "any tick has ended") {
  RenderFixture F;
  RenderSystem& RS = RenderSystem::GetInstance();

  const entt::entity Unit = F.Request("objects_new_still");
  F.Render();
  RS.PlaceUnitsBetweenTicks(0.75f);

  CHECK(F.Objects(Unit)->Position == kPosition);
}

// drawn scaled, then turned, then moved, as the unit's scene node put them
// together
TEST_CASE("UnitRenderObjects - a unit is drawn standing on its surface "
          "normal, where it is") {
  RenderFixture F;
  RenderSystem& RS = RenderSystem::GetInstance();

  const entt::entity Unit = F.Request("objects_transform");
  const Vec3 Normal = Vec3(0.f, 0.f, 1.f);
  RS.RenderQueue->Enqueue(RotateEntToSurfaceNormalEvent(Unit, Normal));
  F.Render();
  RS.PlaceUnitsBetweenTicks(0.f);

  const Mat4 T = F.Objects(Unit)->Transform();
  const Vec3 Origin = T.TransformPoint(Vec3::Zero());
  const Vec3 Up = T.TransformPoint(Vec3::UnitY()) - Origin;
  CHECK(Origin == kPosition);
  CHECK(Up.x == doctest::Approx(Normal.x));
  CHECK(Up.y == doctest::Approx(Normal.y));
  CHECK(Up.z == doctest::Approx(Normal.z));
}

TEST_CASE("UnitRenderObjects - a selected unit is drawn red to its owner, "
          "and a colour a unit can't be is reported and ignored") {
  RenderFixture F;
  RenderSystem& RS = RenderSystem::GetInstance();

  const entt::entity Unit = F.Request("objects_selected");
  RS.RenderQueue->Enqueue(ChangeEntMaterialEvent(Unit, "RED_UNIT"));
  F.Render();
  CHECK_EQ(F.Objects(Unit)->Material, "RED_UNIT");

  RS.RenderQueue->Enqueue(ChangeEntMaterialEvent(Unit, "BLUE"));
  F.Render();
  CHECK_EQ(F.Objects(Unit)->Material, "RED_UNIT");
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
