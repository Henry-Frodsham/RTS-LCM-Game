// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "DetachedRenderQueue.h"
#include "sim/ECSHelper.h"
#include "sim/EntityConstructionTemplates.h"
#include "core/ErrorReporter.h"
#include "sim/UnitRenderEvent.h"

// a city or unit is built by one handler from one command. it used to be a
// chain of about a dozen events, each adding one component, and the instance
// thread queued them one at a time while the world thread could take the
// queue mid-chain - so a tick could see a unit with a position but no owner,
// health or range. these check the whole entity arrives at once, and that
// the render side is still asked for its objects in the order it needs.
// filling a new unit's range cache is WorldManager's (UnitRangeTests.cpp)

namespace {
const Vec3 kPosition(0.5f, 0.f, -5.f);
const Vec3 kSurfaceNormal(0.f, 1.f, 0.f);

SpawnUnitCommand MakeUnitCommand(int OwnerID) {
  return SpawnUnitCommand("spawn_unit_node", "unit.gltf", "spawn_unit_ent",
                          kPosition, kSurfaceNormal,
                          {BiomeType::Plains, BiomeType::Forest}, 80.f, 12.f,
                          7.5f, OwnerID, 2.f);
}

SpawnCityCommand MakeCityCommand(int OwnerID) {
  return SpawnCityCommand("spawn_city_node", "city.gltf", "spawn_city_ent",
                          kPosition, kSurfaceNormal,
                          {BiomeType::Plains, BiomeType::Desert}, 30, OwnerID);
}

// the only owned entity in the registry, which is the only entity: each test
// has a registry of its own, and cities and units are always owned
entt::entity OnlyEntity(entt::registry* Registry) {
  auto View = Registry->view<OwnershipComponent>();
  REQUIRE(View.size() == 1);
  return *View.begin();
}

// every unit render event that tells the render side to make or destroy
// something, by name, in the order they would be handled
struct RenderLog {
  std::vector<std::string> Names;

  explicit RenderLog(EventBus* Bus) {
    Bus->Subscribe<CreateSceneNodeEvent>(
        [this](const CreateSceneNodeEvent&) { Names.push_back("node"); });
    Bus->Subscribe<CreateUnitMeshEvent>(
        [this](const CreateUnitMeshEvent&) { Names.push_back("mesh"); });
    Bus->Subscribe<AddOwnerShipToEntEvent>(
        [this](const AddOwnerShipToEntEvent&) { Names.push_back("owner"); });
    Bus->Subscribe<RotateEntToSurfaceNormalEvent>(
        [this](const RotateEntToSurfaceNormalEvent&) {
          Names.push_back("orient");
        });
    Bus->Subscribe<CreateFacingArrowEvent>(
        [this](const CreateFacingArrowEvent&) { Names.push_back("arrow"); });
    Bus->Subscribe<DestroyUnitRenderObjectsEvent>(
        [this](const DestroyUnitRenderObjectsEvent&) {
          Names.push_back("destroy");
        });
  }
};
}  // namespace

// ---------------------------------------------------------------- units

TEST_CASE("Spawn - one dispatch of a unit command builds the whole unit, "
         "every component from the command") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());

  Factory.CommandQueue->Enqueue(MakeUnitCommand(4));
  Factory.ApplyQueuedCommands();

  const entt::entity Unit = OnlyEntity(&Registry);
  REQUIRE(Registry.all_of<MeshComponent, TransformComponent,
                          OwnershipComponent, HealthComponent,
                          FacingComponent, FacingArrowComponent,
                          MeleeAttackComponent, RangeCacheComponent,
                          ExistableComponent, MovableComponent,
                          SelectableComponent>(Unit));

  CHECK(Registry.get<MeshComponent>(Unit).MeshName == "unit.gltf");
  // what a click picks: the command's, which default to unit.gltf's bounds
  const SpawnUnitCommand Defaults = MakeUnitCommand(1);
  CHECK_EQ(Registry.get<SelectableComponent>(Unit).Radius,
           Defaults.PickRadius);
  CHECK_EQ(Registry.get<SelectableComponent>(Unit).Height,
           Defaults.PickHeight);
  CHECK(Registry.all_of<DestroyableComponent>(Unit));

  const auto& Transform = Registry.get<TransformComponent>(Unit);
  CHECK(Transform.Position == kPosition);
  CHECK(Transform.Up == kSurfaceNormal);

  const auto& Ownership = Registry.get<OwnershipComponent>(Unit);
  CHECK_EQ(Ownership.PlayerID, 4);

  const auto& Health = Registry.get<HealthComponent>(Unit);
  CHECK(Health.Health == 80.f);
  CHECK(Health.MaxHealth == 80.f);

  // a fresh unit faces an arbitrary direction along the surface
  const Vec3 Forward = Registry.get<FacingComponent>(Unit).Forward;
  CHECK(Forward.Dot(kSurfaceNormal) == doctest::Approx(0.f));
  CHECK(Forward.Length() == doctest::Approx(1.f));

  CHECK_FALSE(Registry.get<FacingArrowComponent>(Unit).Shown);
  CHECK(Registry.get<MeleeAttackComponent>(Unit).Damage == 7.5f);

  const auto& Range = Registry.get<RangeCacheComponent>(Unit);
  CHECK(Range.Range == 12.f);
  CHECK(Range.EntitiesInRange.empty());

  const auto& Existable = Registry.get<ExistableComponent>(Unit);
  CHECK(Existable.ExistableBiomes.at(BiomeType::Plains));
  CHECK(Existable.ExistableBiomes.at(BiomeType::Forest));
  CHECK_FALSE(Existable.ExistableBiomes.at(BiomeType::Ocean));

  const auto& Movable = Registry.get<MovableComponent>(Unit);
  CHECK(Movable.Speed == 2.f);
  CHECK(Movable.MovableBiomes.at(BiomeType::Plains));
  CHECK_FALSE(Movable.MovableBiomes.at(BiomeType::Mountain));
  CHECK(Movable.Path.empty());
}

TEST_CASE("Spawn - SpawnUnit returns the unit it built") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());

  const entt::entity Unit = Factory.SpawnUnit(MakeUnitCommand(1));

  CHECK(Unit == OnlyEntity(&Registry));
  CHECK(Registry.all_of<HealthComponent, MovableComponent>(Unit));
}

TEST_CASE("Spawn - a unit's render objects are asked for scene node first "
         "and facing arrow last") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());
  RenderLog Log(&NoRenderer.Bus);

  Factory.CommandQueue->Enqueue(MakeUnitCommand(1));
  Factory.ApplyQueuedCommands();
  NoRenderer.Queue.Dispatch();

  CHECK(Log.Names ==
        std::vector<std::string>{"node", "mesh", "owner", "orient", "arrow"});
}

TEST_CASE("Spawn - a unit destroyed in the same pass it was made in has its "
         "destroy queued behind its creation requests") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());
  RenderLog Log(&NoRenderer.Bus);

  const entt::entity Unit = Factory.SpawnUnit(MakeUnitCommand(1));
  Factory.CommandQueue->Enqueue(DestroyEntityCommand(Unit, 1));
  Factory.ApplyQueuedCommands();
  NoRenderer.Queue.Dispatch();

  CHECK_FALSE(Registry.valid(Unit));
  REQUIRE_FALSE(Log.Names.empty());
  CHECK_EQ(Log.Names.back(), "destroy");
  CHECK_EQ(Log.Names.size(), 6);
}

// --------------------------------------------------------------- cities

TEST_CASE("Spawn - one dispatch of a city command builds the whole city, "
         "with no combat or movement") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());

  Factory.CommandQueue->Enqueue(MakeCityCommand(2));
  Factory.ApplyQueuedCommands();

  const entt::entity City = OnlyEntity(&Registry);
  REQUIRE(Registry.all_of<MeshComponent, TransformComponent,
                          OwnershipComponent, ProducesUnitsComponent,
                          ExistableComponent, SelectableComponent>(City));
  CHECK(Registry.get<MeshComponent>(City).MeshName == "city.gltf");
  const SpawnCityCommand Defaults = MakeCityCommand(2);
  CHECK_EQ(Registry.get<SelectableComponent>(City).Radius,
           Defaults.PickRadius);
  CHECK_EQ(Registry.get<SelectableComponent>(City).Height,
           Defaults.PickHeight);
  CHECK(Registry.all_of<DestroyableComponent>(City));
  CHECK(Registry.get<ProducesUnitsComponent>(City).Trains.empty());
  CHECK(Registry.get<TransformComponent>(City).Position == kPosition);
  CHECK(Registry.get<OwnershipComponent>(City).PlayerID == 2);
  CHECK(Registry.get<ProducesUnitsComponent>(City).NumPerMinute == 30);
  CHECK(Registry.get<ExistableComponent>(City).ExistableBiomes.at(
      BiomeType::Desert));
  CHECK_FALSE(Registry.get<ExistableComponent>(City).ExistableBiomes.at(
      BiomeType::Ocean));

  CHECK_FALSE(Registry.any_of<HealthComponent, FacingComponent,
                              FacingArrowComponent, MeleeAttackComponent,
                              RangeCacheComponent, MovableComponent>(City));
}

TEST_CASE("Spawn - a city's render objects are asked for in order, with no "
         "facing arrow") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, NoRenderer.Links());
  RenderLog Log(&NoRenderer.Bus);

  Factory.CommandQueue->Enqueue(MakeCityCommand(1));
  Factory.ApplyQueuedCommands();
  NoRenderer.Queue.Dispatch();

  CHECK(Log.Names ==
        std::vector<std::string>{"node", "mesh", "owner", "orient"});
}
