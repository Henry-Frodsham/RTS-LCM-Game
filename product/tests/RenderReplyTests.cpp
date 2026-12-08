// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <OGRE/Ogre.h>

#include <entt/entt.hpp>
#include <string>

#include "ECSHelper.h"
#include "EntityConstructionTemplates.h"
#include "ErrorReporter.h"
#include "Player.h"
#include "RenderSystem.h"

// the render side used to write the scene nodes and meshes it made straight
// into the component that asked for them, through a reference into EnTT's
// storage. EnTT removes a component by moving the last one into its slot, so
// a unit dying between asking and being answered left that reference aimed at
// another unit's component - the survivor ended up wearing the dead unit's
// scene node. these cover the replacement: answers keyed by entity, applied
// on the world side only to owners that still exist

namespace {
const Ogre::Vector3 kPosition(0.5f, 0.f, -5.f);
const Ogre::Vector3f kSurfaceNormal(0.f, 1.f, 0.f);

// a registry of the test's own, so units can be destroyed at exactly the
// point in the round trip each test needs
struct ReplyFixture {
  entt::registry Registry;
  ErrorReporter Reporter;
  ECSHelper Factory{&Registry, &Reporter};

  // the render queue is one global shared by every test. these tests drain
  // it, so they start by dropping whatever earlier tests left on it (which
  // isn't theirs to run), and finish by dropping what they leave behind -
  // some of it carries this fixture's FactoryQueue as its reply address, and
  // that is gone once the fixture is
  ReplyFixture() {
    RenderSystem::GetInstance().Init();
    RenderSystem::GetInstance().RenderQueue->Reset();
  }
  ~ReplyFixture() { RenderSystem::GetInstance().RenderQueue->Reset(); }

  // asks for a unit's scene node and mesh, and makes the entity, without
  // letting the render side answer yet
  entt::entity Request(const std::string& Name) {
    auto Entity = EntityTemplates::ConstructMeshEntity(
        &Factory, CreateMeshWorldEntityEvent(Name + "_node", "Sphere.mesh",
                                             Name + "_ent", kPosition));
    Factory.FactoryQueue->Dispatch();
    return *Entity;
  }

  // one render frame, then the world applying what came back
  void RoundTrip() {
    RenderSystem::GetInstance().RenderQueue->Dispatch();
    Factory.FactoryQueue->Dispatch();
  }
};

bool SceneNodeExists(Ogre::SceneNode* AnyLiveNode, const std::string& Name) {
  return AnyLiveNode->getCreator()->hasSceneNode(Name);
}
}  // namespace

TEST_CASE("RenderReply - a unit answered after another unit died gets its own "
          "scene node and mesh, not the dead one's") {
  ReplyFixture F;

  // created first so the survivor is the one EnTT moves into its slot
  const entt::entity Doomed = F.Request("reply_doomed");
  const entt::entity Survivor = F.Request("reply_survivor");

  F.Registry.destroy(Doomed);
  F.RoundTrip();

  OgreComponent* Ogre = F.Registry.try_get<OgreComponent>(Survivor);
  MeshComponent* Mesh = F.Registry.try_get<MeshComponent>(Survivor);
  REQUIRE(Ogre != nullptr);
  REQUIRE(Mesh != nullptr);
  REQUIRE(Ogre->EntityNode != nullptr);
  REQUIRE(Mesh->Entity != nullptr);

  CHECK(Ogre->EntityNode->getName() == "reply_survivor_node");
  CHECK(Mesh->Entity->getName() == "reply_survivor_ent");
  CHECK(Mesh->Entity->getParentSceneNode() == Ogre->EntityNode);
}

TEST_CASE("RenderReply - a scene node that arrives for a unit that already "
          "died is destroyed rather than left in the scene") {
  ReplyFixture F;

  const entt::entity Doomed = F.Request("reply_orphan");
  const entt::entity Witness = F.Request("reply_orphan_witness");

  F.Registry.destroy(Doomed);
  F.RoundTrip();

  Ogre::SceneNode* WitnessNode =
      F.Registry.get<OgreComponent>(Witness).EntityNode;
  REQUIRE(WitnessNode != nullptr);

  // made, because the render side hadn't heard about the death...
  CHECK(SceneNodeExists(WitnessNode, "reply_orphan_node"));

  // ...and gone once the world side has handed it back
  RenderSystem::GetInstance().RenderQueue->Dispatch();
  CHECK_FALSE(SceneNodeExists(WitnessNode, "reply_orphan_node"));
  CHECK(SceneNodeExists(WitnessNode, "reply_orphan_witness_node"));
}

TEST_CASE("RenderReply - an answer for a dead unit is not applied to a new "
          "unit that was given the same entity id") {
  ReplyFixture F;

  const entt::entity Doomed = F.Request("reply_recycled_old");
  F.Registry.destroy(Doomed);

  // EnTT hands the freed id straight back out, with its version bumped
  const entt::entity Reused = F.Request("reply_recycled_new");
  REQUIRE(entt::to_entity(Reused) == entt::to_entity(Doomed));
  REQUIRE(Reused != Doomed);

  F.RoundTrip();

  OgreComponent& Ogre = F.Registry.get<OgreComponent>(Reused);
  MeshComponent& Mesh = F.Registry.get<MeshComponent>(Reused);
  REQUIRE(Ogre.EntityNode != nullptr);
  REQUIRE(Mesh.Entity != nullptr);
  CHECK(Ogre.EntityNode->getName() == "reply_recycled_new_node");
  CHECK(Mesh.Entity->getName() == "reply_recycled_new_ent");
}

TEST_CASE("RenderReply - a full unit that dies before it is answered stops "
          "waiting on its render objects and leaves nothing behind") {
  ReplyFixture F;
  Player Owner(1);

  // the attacking template is the one with every wait-for-render step in it:
  // ownership, orientation and the facing arrow all requeue themselves until
  // the scene node and mesh exist
  auto Doomed = EntityTemplates::CreateAttackingGameObject(
      &F.Factory,
      CreateAttackingEntityEvent("reply_unit_doomed", "Sphere.mesh",
                                 "reply_unit_doomed_ent", kPosition,
                                 kSurfaceNormal, &Owner, {BiomeType::Plains},
                                 100.f, 10.f, 5.f, 1, 3.f));
  const entt::entity Witness = F.Request("reply_unit_witness");

  F.Registry.destroy(*Doomed);

  // enough round trips for every waiting step to have retried, and for the
  // orphaned node to have been handed back and destroyed
  for (int i = 0; i < 4; ++i) {
    F.RoundTrip();
  }

  Ogre::SceneNode* WitnessNode =
      F.Registry.get<OgreComponent>(Witness).EntityNode;
  REQUIRE(WitnessNode != nullptr);
  CHECK_FALSE(SceneNodeExists(WitnessNode, "reply_unit_doomed_node"));
}

TEST_CASE("RenderReply - a unit that lives gets its facing arrow once its "
          "scene node and mesh have come back") {
  ReplyFixture F;
  Player Owner(1);

  auto Unit = EntityTemplates::CreateAttackingGameObject(
      &F.Factory,
      CreateAttackingEntityEvent("reply_arrow_unit", "Sphere.mesh",
                                 "reply_arrow_unit_ent", kPosition,
                                 kSurfaceNormal, &Owner, {BiomeType::Plains},
                                 100.f, 10.f, 5.f, 1, 3.f));
  F.Factory.FactoryQueue->Dispatch();

  for (int i = 0; i < 4; ++i) {
    F.RoundTrip();
  }

  FacingArrowComponent* Arrow = F.Registry.try_get<FacingArrowComponent>(*Unit);
  OgreComponent* Ogre = F.Registry.try_get<OgreComponent>(*Unit);
  REQUIRE(Arrow != nullptr);
  REQUIRE(Ogre != nullptr);
  REQUIRE(Arrow->ArrowNode != nullptr);
  CHECK(Arrow->ArrowObject != nullptr);
  CHECK(Arrow->ArrowNode->getParentSceneNode() == Ogre->EntityNode);
}

// the destroy button. it used to destroy only the render side, leaving the
// entity in the registry with its OgreComponent/MeshComponent pointing at the
// freed node and mesh - combat read them again the very next tick
TEST_CASE("RenderReply - destroying a unit removes it from the registry as "
          "well as its scene node from the scene") {
  ReplyFixture F;

  const entt::entity Doomed = F.Request("reply_destroyed");
  const entt::entity Witness = F.Request("reply_destroyed_witness");
  F.RoundTrip();
  REQUIRE(F.Registry.get<OgreComponent>(Doomed).EntityNode != nullptr);

  F.Factory.FactoryQueue->Enqueue(TryDestroyEntityEvent(Doomed));
  F.RoundTrip();

  CHECK_FALSE(F.Registry.valid(Doomed));

  RenderSystem::GetInstance().RenderQueue->Dispatch();
  Ogre::SceneNode* WitnessNode =
      F.Registry.get<OgreComponent>(Witness).EntityNode;
  REQUIRE(WitnessNode != nullptr);
  CHECK_FALSE(SceneNodeExists(WitnessNode, "reply_destroyed_node"));
  CHECK(SceneNodeExists(WitnessNode, "reply_destroyed_witness_node"));
}

TEST_CASE("RenderReply - destroying a unit before its scene node has come "
          "back still removes both") {
  ReplyFixture F;

  const entt::entity Doomed = F.Request("reply_destroyed_early");
  const entt::entity Witness = F.Request("reply_destroyed_early_witness");

  // destroyed while the render side still owes it a scene node
  F.Factory.FactoryQueue->Enqueue(TryDestroyEntityEvent(Doomed));
  F.Factory.FactoryQueue->Dispatch();
  CHECK_FALSE(F.Registry.valid(Doomed));

  // answered, handed back as an orphan, then destroyed
  F.RoundTrip();
  RenderSystem::GetInstance().RenderQueue->Dispatch();

  Ogre::SceneNode* WitnessNode =
      F.Registry.get<OgreComponent>(Witness).EntityNode;
  REQUIRE(WitnessNode != nullptr);
  CHECK_FALSE(SceneNodeExists(WitnessNode, "reply_destroyed_early_node"));
}
