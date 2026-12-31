// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <utility>
#include <unordered_map>
#include <vector>

#include <entt/entt.hpp>

#include "TestScene.h"
#include "TestThreadIds.h"
#include "DetachedRenderQueue.h"
#include "TestGlobe.h"
#include "TestPlayerInbox.h"
#include "TestResources.h"
#include "engine/core/ErrorReporter.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/input/InputCommand.h"
#include "net/CommandCodec.h"
#include "engine/render/OrbitCamera.h"
#include "engine/render/RenderSystem.h"
#include "render/SceneColours.h"
#include "engine/render/ViewFrustum.h"
#include "sim/CityBuildings.h"
#include "sim/CityHousing.h"
#include "sim/ECSHelper.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/Populate.h"
#include "sim/WorldManager.h"
#include "sim/TransformComponent.h"
#include "ui/CityManagementTab.h"
#include "engine/ui/OverlayController.h"

// a city's housing: the most people it holds, the zone of ground it stands
// on and the houses drawn on it, and the projects that build more. and how
// the renderer draws the zone, and the projects window shows the projects

namespace {
// the construction points housing takes
constexpr int kHousingPoints = 20;

CityProjectSpec Housing() {
  return {"housing", "BUILD HOUSING", kHousingPoints, 250};
}

ZoneSpec TestZone() { return {0.03f, 25, "house.gltf"}; }

PopulationSpec Capped(int32_t Start, int32_t Capacity) {
  PopulationSpec Spec;
  Spec.Start = Start;
  Spec.Mix = {40, 20, 5, 10, 25};
  Spec.SecondsPerPerson = 10.f;
  Spec.Capacity = Capacity;
  return Spec;
}

// a catalogue with one city: its population capped at 500, and Extra (JSON)
// after it, or the reason it was refused
std::optional<EntityCatalogue> CatalogueWith(const std::string& Extra,
                                             std::string* Why,
                                             const char* Archetype = "city") {
  const std::string Stats =
      std::string(Archetype) == "city"
          ? R"("units_per_minute": 0, "population": { "start": 100,
      "seconds_per_person": 10, "capacity": 500, "mix": { "peasants": 40,
      "skilled": 20, "noble": 5, "wealthy": 10, "garrison": 25 } })"
          : R"("mesh": "unit.gltf", "health": 1, "range": 0, "power": 0,
      "speed": 1)";
  const std::string Json = R"({ "destroy_label": "DES",
    "found_without_selection": [ "town" ],
    "blueprints": [ { "name": "town", "label": "TOWN", "archetype": ")" +
                           std::string(Archetype) + R"(",
      "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03, )" +
                           Stats + Extra + "} ] }";
  return EntityCatalogue::Parse(Json, Why);
}

std::string TestHousing() {
  return R"(, "zone": { "radius": 0.03, "people_per_house": 25,
      "house_mesh": "house.gltf" },
    "projects": [ { "name": "housing", "label": "BUILD HOUSING",
      "points": 20, "capacity": 250 } ])";
}

std::string Refusal(const std::string& Extra, const char* Archetype = "city") {
  std::string Why;
  CHECK_FALSE(CatalogueWith(Extra, &Why, Archetype).has_value());
  return Why;
}

// a simulation founding housed towns for player 1, with their inbox, what
// it sends the render side kept, and no globe
struct TownWorld {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  TestPlayerInbox Inbox;
  std::vector<UpdateCityZoneEvent> Zones;
  int Meshes = 0;

  TownWorld() {
    std::string Why;
    const std::optional<EntityCatalogue> Catalogue =
        CatalogueWith(TestHousing(), &Why);
    REQUIRE_MESSAGE(Catalogue.has_value(), Why);
    Factory.SetCatalogue(*Catalogue);
    Inbox.RegisterWith(&Factory, 1);
    NoRenderer.Bus.Subscribe<UpdateCityZoneEvent>(
        [this](const UpdateCityZoneEvent& Event) { Zones.push_back(Event); });
    NoRenderer.Bus.Subscribe<CreateUnitMeshEvent>(
        [this](const CreateUnitMeshEvent&) { ++Meshes; });
  }

  entt::entity Found(const Vec3& At = Vec3(0.f, 1.f, 0.f), int Player = 1) {
    SpawnBlueprintCommand Town("town", "n", "e", At, Vec3::UnitY(),
                               BiomeType::Plains, Player);
    const entt::entity Entity = Factory.SpawnFromBlueprint(Town);
    const bool Placed = Entity != entt::null;
    REQUIRE(Placed);
    NoRenderer.Queue.Dispatch();
    return Entity;
  }

  void Select(entt::entity Entity) {
    const Vec3 Above =
        Registry.get<TransformComponent>(Entity).Position + Vec3::UnitY();
    Factory.Apply(
        SelectAtCursorCommand(1, SimRay(Above, -Vec3::UnitY()), false));
    Inbox.TakeSelectionResults();
  }

  // Points ticks of building, each a construction point done in every city,
  // and the zone of any city it finishes refreshed, as WorldManager::Tick
  // has it
  void Build(int Points) {
    for (int i = 0; i < Points; ++i) {
      for (auto [City, Buildings] :
           Registry.view<CityBuildingsComponent>().each()) {
        Buildings.Built += kWorkPerUnit;
      }
      for (const entt::entity City : AdvanceCityProjects(&Registry)) {
        Factory.RefreshCityZone(City);
      }
    }
    NoRenderer.Queue.Dispatch();
  }

  CityPopulationComponent& People(entt::entity Town) {
    return Registry.get<CityPopulationComponent>(Town);
  }
  CityProjectsComponent& Projects(entt::entity Town) {
    return Registry.get<CityProjectsComponent>(Town);
  }
};

float Distance(const Vec3& A, const Vec3& B) { return (A - B).Length(); }

// Town with a mill whose levels take 2 points, and a 1 point project (index
// 1, after housing), for the order a city builds in
void LineUp(TownWorld* World, entt::entity Town) {
  BuildingSpec Mill;
  Mill.Name = Mill.Label = "mill";
  Mill.Staff[0] = 1;
  Mill.Levels = 1;
  Mill.Points = 2;
  Mill.PerMinute = Mill.Inputs = Mill.Upkeep = Rates();
  BuildingsSpec Spec;
  Spec.Buildings = {Mill};
  World->Registry.emplace_or_replace<CityBuildingsComponent>(
      Town, StartingBuildings(Spec, {}));
  World->Projects(Town).Available.push_back({"walls", "BUILD WALLS", 1, 0, 0});
  World->Select(Town);
}

const Stake kFunder{entt::null, 0, 100};

// ---------------------------------------------------------------- the UI

OverlayController& Overlays() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  return *RS.GetOverlayController();
}

int NextThreadNumber() {
  return NextTestThread();
}

// a tab wired to an instance's inbox as PlayerUI wires it, with the
// projects its buttons start kept
struct ProjectsWorld {
  int Thread = NextThreadNumber();
  EventBus Bus;
  EventQueue Inbox{&Bus};
  CityManagementTab Tab{Thread};
  std::vector<std::string> Started;
  std::vector<bool> Queued;

  ProjectsWorld() {
    Tab.Listen(Bus, &Inbox, nullptr,
               [this](const std::string& Project, bool Queue) {
                 Started.push_back(Project);
                 Queued.push_back(Queue);
               });
    Tab.ShowFor(std::string("Sargot"));
  }

  const UiElement* Find(const std::string& Name) const {
    return Overlays().GetModel().Find(Name + "_" + std::to_string(Thread));
  }

  void Press(const std::string& Name) {
    const UiElement* Box = Find(Name);
    REQUIRE(Box != nullptr);
    const float X = Box->Left + Box->Width * 0.5f;
    const float Y = Box->Top + Box->Height * 0.5f;
    OverlayController& Control = Overlays();
    Control.OverlayPressedCheck(PressActionCommand(
        ActionContext(X, Y, true, Thread, nullptr), false));
    Control.OverlayPressedCheck(PressActionCommand(
        ActionContext(X, Y, false, Thread, nullptr), true));
    Inbox.Dispatch();
  }
};
}  // namespace

// --------------------------------------------------------------- capacity

TEST_CASE("Housing - a city starts no fuller than its capacity, and grows "
          "until it is full") {
  CHECK_EQ(StartingPopulation(Capped(100, 500)).Total(), 100);
  CHECK_EQ(StartingPopulation(Capped(100, 60)).Total(), 60);
  CHECK_EQ(StartingPopulation(Capped(100, -5)).Capacity, 0);
  CHECK_EQ(StartingPopulation(Capped(100, -5)).Total(), 0);

  entt::registry Registry;
  const entt::entity Town = Registry.create();
  Registry.emplace<CityPopulationComponent>(
      Town, StartingPopulation(Capped(98, 100)));
  auto& People = Registry.get<CityPopulationComponent>(Town);
  for (int i = 0; i < 200 * 5; ++i) {
    GrowCities(&Registry);
  }
  CHECK_EQ(People.Total(), 100);

  // with room again, the next head comes a whole interval later
  People.Capacity = 101;
  for (int i = 0; i < 199; ++i) {
    GrowCities(&Registry);
  }
  CHECK_EQ(People.Total(), 100);
  GrowCities(&Registry);
  CHECK_EQ(People.Total(), 101);
}

TEST_CASE("Housing - a city with no capacity given has no limit") {
  PopulationSpec Spec = Capped(10, 0);
  Spec.Capacity = PopulationSpec{}.Capacity;
  CHECK_EQ(StartingPopulation(Spec).Capacity, kNoCapacity);
}

// ------------------------------------------------------------------ zone

TEST_CASE("Housing - a zone keeps the ground per head it started with") {
  const ZoneSpec Zone = TestZone();
  CHECK_EQ(ZoneRadius(Zone, 500, 500), doctest::Approx(0.03f));
  CHECK_EQ(ZoneRadius(Zone, 500, 1000),
           doctest::Approx(0.03f * std::sqrt(2.f)));
  CHECK_EQ(ZoneRadius(Zone, 500, 0), doctest::Approx(0.f));
  // nothing to go by: the blueprint's radius
  CHECK_EQ(ZoneRadius(Zone, 0, 750), doctest::Approx(0.03f));
  CHECK_EQ(ZoneRadius(Zone, kNoCapacity, 750), doctest::Approx(0.03f));
  CHECK_EQ(ZoneRadius(Zone, 500, kNoCapacity), doctest::Approx(0.03f));
}

TEST_CASE("Housing - a house for every PeoplePerHouse a city holds") {
  CHECK_EQ(HousesFor(TestZone(), 500), 20);
  CHECK_EQ(HousesFor(TestZone(), 760), 30);
  CHECK_EQ(HousesFor(TestZone(), 24), 0);
  CHECK_EQ(HousesFor(TestZone(), -100), 0);
  CHECK_EQ(HousesFor({0.03f, 0, "house.gltf"}, 500), 0);
  // a city with no limit has a drawable number
  CHECK_LE(HousesFor(TestZone(), kNoCapacity), 2000);
}

TEST_CASE("Housing - a city's layout off the globe: a closed ring round it, "
          "and its houses spread inside, none on another") {
  const Vec3 Centre(1.f, 2.f, 3.f);
  const CityLayout Layout = LayOutCity(Centre, Vec3::UnitY(), 0.03f, 20,
                                       nullptr);
  REQUIRE_GE(Layout.Outline.size(), 3u);
  CHECK(Layout.Outline.front() == Layout.Outline.back());
  for (const GroundPoint& Point : Layout.Outline) {
    CHECK_EQ(Distance(Point.Position, Centre),
             doctest::Approx(0.03f).epsilon(0.001));
    CHECK_EQ(Point.Position.y, doctest::Approx(Centre.y));
    CHECK(Point.Up == Vec3::UnitY());
  }
  REQUIRE_EQ(Layout.Houses.size(), 20u);
  for (std::size_t i = 0; i < Layout.Houses.size(); ++i) {
    CHECK_LT(Distance(Layout.Houses[i].Position, Centre), 0.03f);
    CHECK(Layout.Houses[i].Up == Vec3::UnitY());
    for (std::size_t j = 0; j < i; ++j) {
      CHECK_GT(Distance(Layout.Houses[i].Position, Layout.Houses[j].Position),
               0.004f);
    }
  }
  CHECK(LayOutCity(Centre, Vec3::UnitY(), 0.03f, 0, nullptr).Houses.empty());
}

TEST_CASE("Housing - on the globe, the ring and houses stand on the ground") {
  const Globe& World = TestGlobe();
  const Vec3 Up = World.GetTile(0).GetCenter();
  const Vec3 Centre = World.GetTileSurfacePosition(0) + World.GetCenter();
  const CityLayout Layout = LayOutCity(Centre, Up, 0.03f, 10, &World);
  const float Lowest = World.GetRadius() * 0.95f;
  const float Highest = World.GetRadius() * (1.f + Globe::kHeightScale);
  for (const GroundPoint& House : Layout.Houses) {
    const float Out = Distance(House.Position, World.GetCenter());
    CHECK_GE(Out, Lowest);
    CHECK_LE(Out, Highest);
    CHECK_GT(House.Up.Dot(Up), 0.5f);
  }
  for (const GroundPoint& Point : Layout.Outline) {
    CHECK_LE(Distance(Point.Position, World.GetCenter()), Highest);
    CHECK_GT(Point.Up.Dot(Up), 0.5f);
  }
}

// the highest tile of the test globe: the steepest ground to stand on
uint32_t HighestTile(const Globe& World) {
  uint32_t Best = 0;
  for (uint32_t i = 1; i < World.GetTileCount(); ++i) {
    if (World.GetTile(i).GetElevation() > World.GetTile(Best).GetElevation()) {
      Best = i;
    }
  }
  return Best;
}

TEST_CASE("Housing - the globe's surface passes through every tile as "
          "drawn, with a normal across its slope") {
  const Globe& World = TestGlobe();
  const uint32_t Peak = HighestTile(World);
  REQUIRE_GT(World.GetTile(Peak).GetElevation(), 0.f);
  const Vec3 Dir = World.GetTile(Peak).GetCenter();
  const Globe::SurfaceSample Here = World.SampleSurface(Dir);
  const Vec3 Tile = World.GetTileSurfacePosition(Peak);
  CHECK_EQ(Here.Position.x, doctest::Approx(Tile.x));
  CHECK_EQ(Here.Position.y, doctest::Approx(Tile.y));
  CHECK_EQ(Here.Position.z, doctest::Approx(Tile.z));
  CHECK_EQ(Here.Normal.Length(), doctest::Approx(1.f));
  CHECK_GT(Here.Normal.Dot(Dir), 0.f);

  // a step either way along the ground is square to the normal
  const Vec3 Step = Dir.Perpendicular() * 0.001f;
  const Vec3 Ground = World.SampleSurface(Dir + Step).Position -
                      World.SampleSurface(Dir - Step).Position;
  CHECK_EQ(Ground.Normalised().Dot(Here.Normal),
           doctest::Approx(0.f).epsilon(0.05));
  // and sampling the same place twice gives the same answer
  CHECK(World.SampleSurface(Dir).Position == Here.Position);
  CHECK(World.SampleSurface(Dir).Normal == Here.Normal);
}

TEST_CASE("Housing - on high ground every house and every corner of the "
          "zone line takes the slope under it, not the city's") {
  const Globe& World = TestGlobe();
  const uint32_t Peak = HighestTile(World);
  const Vec3 Up = World.GetTile(Peak).GetCenter();
  const Vec3 Centre = World.GetTileSurfacePosition(Peak) + World.GetCenter();
  const CityLayout Layout = LayOutCity(Centre, Up, 0.03f, 20, &World);
  int Tilted = 0;
  for (const GroundPoint& House : Layout.Houses) {
    const Globe::SurfaceSample Ground =
        World.SampleSurface(House.Position - World.GetCenter());
    CHECK_EQ(Distance(House.Position, Ground.Position + World.GetCenter()),
             doctest::Approx(0.f).epsilon(1e-4));
    CHECK_GT(House.Up.Dot(Ground.Normal), 0.999f);
    if (House.Up.Dot(Up) < 0.999f) ++Tilted;
  }
  CHECK_GT(Tilted, 0);
  // no two neighbours of the line lean exactly alike on a mountain
  int Differ = 0;
  for (std::size_t i = 1; i < Layout.Outline.size(); ++i) {
    if (!(Layout.Outline[i].Up == Layout.Outline[i - 1].Up)) ++Differ;
  }
  CHECK_GT(Differ, 0);
}

// -------------------------------------------------------------- projects

TEST_CASE("Housing - a project starts once, by name, and not while another "
          "is under way") {
  CityProjectsComponent City;
  City.Available = {Housing()};
  CHECK_EQ(City.Percent(), 0);
  CHECK_FALSE(City.Start("castle"));
  CHECK_EQ(City.Active, -1);
  REQUIRE(City.Start("housing"));
  CHECK_EQ(City.Active, 0);
  CHECK_EQ(City.Needed, kHousingPoints * kWorkPerUnit);
  CHECK_FALSE(City.Start("housing"));

  City.Done = City.Needed / 2;
  CHECK_EQ(City.Percent(), 50);
  City.Done = City.Needed * 2;
  CHECK_EQ(City.Percent(), 100);
}

TEST_CASE("Housing - building housing takes its points of construction, "
          "then houses 250 more, and the city can build again") {
  entt::registry Registry;
  const entt::entity Town = Registry.create();
  Registry.emplace<CityPopulationComponent>(
      Town, StartingPopulation(Capped(100, 500)));
  auto& Buildings = Registry.emplace<CityBuildingsComponent>(Town);
  auto& Projects = Registry.emplace<CityProjectsComponent>(Town);
  Projects.Available = {Housing()};
  REQUIRE(Projects.Start("housing"));

  for (int i = 0; i < kHousingPoints - 1; ++i) {
    Buildings.Built += kWorkPerUnit;
    CHECK(AdvanceCityProjects(&Registry).empty());
    CHECK_EQ(Buildings.Built, 0);
  }
  CHECK_EQ(Registry.get<CityPopulationComponent>(Town).Capacity, 500);
  CHECK_EQ(Projects.Percent(), 95);
  // a tick with no construction builds nothing
  CHECK(AdvanceCityProjects(&Registry).empty());
  Buildings.Built += kWorkPerUnit;
  const std::vector<entt::entity> Done = AdvanceCityProjects(&Registry);
  REQUIRE_EQ(Done.size(), 1u);
  CHECK(Done[0] == Town);
  CHECK_EQ(Registry.get<CityPopulationComponent>(Town).Capacity, 750);
  CHECK_EQ(Projects.Active, -1);

  // construction with nothing under way is lost
  Buildings.Built += 100 * kWorkPerUnit;
  AdvanceCityProjects(&Registry);
  CHECK_EQ(Buildings.Built, 0);
  REQUIRE(Projects.Start("housing"));
  CHECK_EQ(Projects.Percent(), 0);
}

TEST_CASE("City management tab - a project's button says what it costs "
          "and the construction it takes") {
  ProjectsWorld World;
  CityProjectSpec Dear = Housing();
  Dear.Cost = 150;
  CityProjectSpec Free = Housing();
  Free.Points = 0;
  CityProjectsEvent Event({Dear, Housing(), Free}, -1, 0);
  World.Tab.ShowProjects(Event);
  for (const auto& [Button, Caption] :
       {std::pair{"city_project_0", "BUILD HOUSING (150, 20 pts)"},
        std::pair{"city_project_1", "BUILD HOUSING (20 pts)"},
        std::pair{"city_project_2", "BUILD HOUSING"}}) {
    const UiElement* Found = World.Find(Button);
    REQUIRE(Found != nullptr);
    REQUIRE_FALSE(Found->Children.empty());
    CHECK_EQ(Overlays().GetModel().Find(Found->Children[0])->Caption,
             std::string(Caption));
  }
}

TEST_CASE("Housing - a project finishing in a city with no limit leaves it "
          "with none") {
  entt::registry Registry;
  const entt::entity Town = Registry.create();
  PopulationSpec Spec = Capped(10, 0);
  Spec.Capacity = kNoCapacity;
  Registry.emplace<CityPopulationComponent>(Town, StartingPopulation(Spec));
  auto& Projects = Registry.emplace<CityProjectsComponent>(Town);
  Projects.Available = {{"quick", "QUICK", 1, 250}};
  REQUIRE(Projects.Start("quick"));
  Registry.emplace<CityBuildingsComponent>(Town).Built = kWorkPerUnit;
  CHECK_EQ(AdvanceCityProjects(&Registry).size(), 1u);
  CHECK_EQ(Registry.get<CityPopulationComponent>(Town).Capacity, kNoCapacity);
}

TEST_CASE("Housing - two simulations build alike, and the state hash sees "
          "every tick of it") {
  TownWorld A;
  TownWorld B;
  A.Projects(A.Found()).Start("housing");
  B.Projects(B.Found()).Start("housing");
  const uint64_t Before = HashSimulation(A.Registry);
  CHECK_EQ(Before, HashSimulation(B.Registry));
  A.Build(1);
  CHECK_NE(HashSimulation(A.Registry), Before);
  A.Build(kHousingPoints - 1);
  B.Build(kHousingPoints);
  CHECK_EQ(HashSimulation(A.Registry), HashSimulation(B.Registry));
}

// ------------------------------------------------------------ blueprints

TEST_CASE("Housing - the game's city holds 500, has a zone of houses and "
          "no mesh, and builds housing for 250 more") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const EntityBlueprint* City = Game->Find("city");
  REQUIRE(City != nullptr);
  CHECK(City->Mesh.empty());
  CHECK_EQ(City->Population.Capacity, 500);
  CHECK_GT(City->Zone.Radius, 0.f);
  CHECK_GT(City->Zone.PeoplePerHouse, 0);
  CHECK_EQ(City->Zone.HouseMesh, "house.gltf");
  REQUIRE_FALSE(City->Projects.empty());
  // as Housing(), but for what it costs (MoneyTests.cpp)
  CityProjectSpec Expected = Housing();
  Expected.Cost = City->Projects[0].Cost;
  CHECK(City->Projects[0] == Expected);
}

TEST_CASE("Housing - a blueprint's zone and projects are read as given, "
          "and are none without them") {
  std::string Why;
  std::optional<EntityCatalogue> Catalogue =
      CatalogueWith(TestHousing(), &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  const EntityBlueprint* Town = Catalogue->Find("town");
  CHECK_EQ(Town->Population.Capacity, 500);
  CHECK_EQ(Town->Zone.Radius, doctest::Approx(0.03f));
  CHECK_EQ(Town->Zone.PeoplePerHouse, 25);
  CHECK_EQ(Town->Zone.HouseMesh, "house.gltf");
  REQUIRE_EQ(Town->Projects.size(), 1u);
  CHECK(Town->Projects[0] == Housing());

  Catalogue = CatalogueWith("", &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  CHECK_EQ(Catalogue->Find("town")->Zone.Radius, 0.f);
  CHECK(Catalogue->Find("town")->Projects.empty());
}

TEST_CASE("Housing - a blueprint's capacity, zone and projects are refused "
          "when they can't be used") {
  const auto Zone = [](const std::string& Radius, const std::string& People,
                       const std::string& Mesh) {
    return R"(, "zone": { "radius": )" + Radius +
           R"(, "people_per_house": )" + People + R"(, "house_mesh": )" +
           Mesh + " }";
  };
  const auto Project = [](const std::string& Body) {
    return R"(, "projects": [ )" + Body + " ]";
  };
  const std::string Good =
      R"({ "name": "h", "label": "H", "points": 30, "capacity": 250 })";

  CHECK_NE(Refusal(Zone("0", "25", R"("house.gltf")")).find("radius"),
           std::string::npos);
  CHECK_NE(Refusal(Zone("0.03", "0", R"("house.gltf")"))
               .find("people_per_house"),
           std::string::npos);
  CHECK_NE(Refusal(Zone("0.03", "25", R"("")")).find("house_mesh"),
           std::string::npos);
  CHECK_NE(Refusal(R"(, "zone": 3)").find("not an object"),
           std::string::npos);
  CHECK_NE(Refusal(R"(, "projects": {})").find("not a list"),
           std::string::npos);
  CHECK_NE(Refusal(Project("3")).find("not an object"), std::string::npos);
  CHECK_NE(Refusal(Project(R"({ "name": "h", "label": "H", "points": 0,
      "capacity": 1 })"))
               .find("points"),
           std::string::npos);
  CHECK_NE(Refusal(Project(R"({ "name": "h", "label": "H", "points": 1e9,
      "capacity": 1 })"))
               .find("points"),
           std::string::npos);
  CHECK_NE(Refusal(Project(R"({ "name": "h", "label": "H",
      "capacity": 1 })"))
               .find("points"),
           std::string::npos);
  CHECK_NE(Refusal(Project(R"({ "name": "h", "label": "H", "points": 1,
      "capacity": -1 })"))
               .find("below zero"),
           std::string::npos);
  CHECK_NE(Refusal(Project(R"({ "name": "", "label": "H", "points": 1,
      "capacity": 1 })"))
               .find("empty name"),
           std::string::npos);
  CHECK_NE(Refusal(Project(Good + ", " + Good)).find("two projects"),
           std::string::npos);
  CHECK_NE(Refusal(TestHousing(), "unit").find("only a city has a zone"),
           std::string::npos);
}

TEST_CASE("Housing - a population can't start above its capacity, and a "
          "unit can't go without a mesh though a city can") {
  std::string Why;
  const std::string Over = R"({ "destroy_label": "DES",
    "found_without_selection": [], "blueprints": [ { "name": "t",
      "label": "T", "archetype": "city", "biomes": [ "Plains" ],
      "pick_radius": 0.02, "pick_height": 0.03, "units_per_minute": 0,
      "population": { "start": 100, "seconds_per_person": 10,
      "capacity": 50, "mix": { "peasants": 100 } } } ] })";
  CHECK_FALSE(EntityCatalogue::Parse(Over, &Why).has_value());
  CHECK_NE(Why.find("above its \"capacity\""), std::string::npos);

  const std::string Bare = R"({ "destroy_label": "DES",
    "found_without_selection": [], "blueprints": [ { "name": "u",
      "label": "U", "archetype": "unit", "biomes": [ "Plains" ],
      "pick_radius": 0.02, "pick_height": 0.03, "health": 1, "range": 0,
      "power": 0, "speed": 1 } ] })";
  CHECK_FALSE(EntityCatalogue::Parse(Bare, &Why).has_value());
  CHECK_NE(Why.find("no \"mesh\""), std::string::npos);
}

TEST_CASE("Housing - a city's capacity, zone and projects go over the wire "
          "with its command") {
  SpawnCityCommand City("n", "", "e", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
                        {BiomeType::Plains}, 30, 2);
  City.Population = Capped(100, 500);
  City.Zone = TestZone();
  City.Projects = {Housing(), {"walls", "BUILD WALLS", 60, 0}};
  std::vector<uint8_t> Wire;
  CommandCodec::Encode(QueuedCommand{1, 2, 0, City}, &Wire);
  size_t Offset = 0;
  const std::optional<QueuedCommand> Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  const auto& Back = std::get<SpawnCityCommand>(Got->Command);
  CHECK_EQ(Back.Population.Capacity, 500);
  CHECK_EQ(Back.Zone.Radius, 0.03f);
  CHECK_EQ(Back.Zone.PeoplePerHouse, 25);
  CHECK_EQ(Back.Zone.HouseMesh, "house.gltf");
  CHECK(Back.Projects == City.Projects);

  const QueuedCommand Start{3, 2, 1, StartCityProjectCommand(2, "housing")};
  Wire.clear();
  CommandCodec::Encode(Start, &Wire);
  Offset = 0;
  const std::optional<QueuedCommand> Started =
      CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Started.has_value());
  CHECK_EQ(std::get<StartCityProjectCommand>(Started->Command).Project,
           "housing");
  CHECK_EQ(std::get<StartCityProjectCommand>(Started->Command).PlayerId, 2);
}

// ----------------------------------------------------------- the world

TEST_CASE("Housing - a city is founded as a zone of houses with no mesh, "
          "picked anywhere on its ground") {
  TownWorld World;
  const entt::entity Town = World.Found();
  CHECK_EQ(World.Meshes, 0);
  REQUIRE_EQ(World.Zones.size(), 1u);
  const UpdateCityZoneEvent& Zone = World.Zones[0];
  CHECK(Zone.City == Town);
  CHECK_EQ(Zone.HouseMesh, "house.gltf");
  CHECK_EQ(Zone.Houses.size(), 20u);
  CHECK(Zone.Outline.front() == Zone.Outline.back());
  CHECK_EQ(World.Registry.get<CityZoneComponent>(Town).Radius,
           doctest::Approx(0.03f));
  CHECK_EQ(World.Registry.get<SelectableComponent>(Town).ZoneRadius,
           doctest::Approx(0.03f));
  CHECK_EQ(World.People(Town).Capacity, 500);
}

TEST_CASE("Housing - the player builds housing in the city on their tab, "
          "and its zone grows round the new houses") {
  TownWorld World;
  const entt::entity Town = World.Found();
  World.Select(Town);
  World.Factory.Apply(StartCityProjectCommand(1, "housing"));
  CHECK_EQ(World.Projects(Town).Active, 0);
  World.Zones.clear();

  World.Build(kHousingPoints);
  CHECK_EQ(World.People(Town).Capacity, 750);
  REQUIRE_EQ(World.Zones.size(), 1u);
  CHECK_EQ(World.Zones[0].Houses.size(), 30u);
  const float Grown = 0.03f * std::sqrt(1.5f);
  CHECK_EQ(World.Registry.get<CityZoneComponent>(Town).Radius,
           doctest::Approx(Grown));
  CHECK_EQ(World.Registry.get<SelectableComponent>(Town).ZoneRadius,
           doctest::Approx(Grown));
}

TEST_CASE("Housing - a queued project waits for the one under way, is paid "
          "for as it joins, and starts as the one before it finishes") {
  TownWorld World;
  const entt::entity Town = World.Found();
  World.Select(Town);
  World.Projects(Town).Available.push_back({"walls", "BUILD WALLS", 10, 0, 0});

  // nothing under way: queueing starts it at once
  World.Factory.Apply(StartCityProjectCommand(1, "housing", true));
  CHECK_EQ(World.Projects(Town).Active, 0);
  CHECK(World.Projects(Town).Queued.empty());

  World.Factory.Apply(StartCityProjectCommand(1, "walls", true));
  CHECK_EQ(World.Projects(Town).Queued, std::vector<int32_t>{1});
  // neither the one under way nor one already waiting joins again
  World.Factory.Apply(StartCityProjectCommand(1, "housing", true));
  World.Factory.Apply(StartCityProjectCommand(1, "walls", true));
  CHECK_EQ(World.Projects(Town).Queued, std::vector<int32_t>{1});
  // an unqueued press while one is under way does nothing
  World.Factory.Apply(StartCityProjectCommand(1, "walls"));
  CHECK_EQ(World.Projects(Town).Active, 0);

  World.Build(kHousingPoints);
  CHECK_EQ(World.Projects(Town).Active, 1);
  CHECK(World.Projects(Town).Queued.empty());
  World.Build(10);
  CHECK_EQ(World.Projects(Town).Active, -1);
}

TEST_CASE("Housing - a project started with levels already funded waits "
          "for them, however it was asked for") {
  TownWorld World;
  const entt::entity Town = World.Found();
  LineUp(&World, Town);
  auto& Buildings = World.Registry.get<CityBuildingsComponent>(Town);
  REQUIRE(FundLevel(&Buildings, 0, kFunder));
  World.Factory.Apply(StartCityProjectCommand(1, "walls"));
  CHECK_EQ(World.Projects(Town).Active, -1);
  CHECK_EQ(World.Projects(Town).Queued, std::vector<int32_t>{1});
  World.Build(1);
  CHECK_EQ(Buildings.Levels[0], 1);
  CHECK_EQ(World.Projects(Town).Active, -1);
  // the level is built, and the project starts at once
  World.Build(1);
  CHECK_EQ(Buildings.Levels[0], 2);
  CHECK_EQ(World.Projects(Town).Active, 1);
  World.Build(1);
  CHECK_EQ(World.Projects(Town).Active, -1);
  // with nothing to wait for it starts at once
  World.Factory.Apply(StartCityProjectCommand(1, "walls"));
  CHECK_EQ(World.Projects(Town).Active, 1);
}

TEST_CASE("Housing - a level funded while a project is under way is built "
          "after it, but before a project queued after the level") {
  TownWorld World;
  const entt::entity Town = World.Found();
  LineUp(&World, Town);
  auto& Buildings = World.Registry.get<CityBuildingsComponent>(Town);
  World.Factory.Apply(StartCityProjectCommand(1, "housing"));
  REQUIRE_EQ(World.Projects(Town).Active, 0);
  REQUIRE(FundLevel(&Buildings, 0, kFunder));
  World.Factory.Apply(StartCityProjectCommand(1, "walls", true));
  CHECK_EQ(World.Projects(Town).Queued, std::vector<int32_t>{1});
  World.Build(kHousingPoints);
  // the level was funded first: the project waits
  CHECK_EQ(World.Projects(Town).Active, -1);
  CHECK_EQ(World.Projects(Town).Queued, std::vector<int32_t>{1});
  World.Build(2);
  CHECK_EQ(Buildings.Levels[0], 2);
  CHECK_EQ(World.Projects(Town).Active, 1);
  CHECK(World.Projects(Town).Queued.empty());
}

TEST_CASE("Housing - a project queued before a level is funded is built "
          "before it") {
  TownWorld World;
  const entt::entity Town = World.Found();
  LineUp(&World, Town);
  auto& Buildings = World.Registry.get<CityBuildingsComponent>(Town);
  World.Factory.Apply(StartCityProjectCommand(1, "housing"));
  World.Factory.Apply(StartCityProjectCommand(1, "walls", true));
  REQUIRE(FundLevel(&Buildings, 0, kFunder));
  World.Build(kHousingPoints);
  CHECK_EQ(World.Projects(Town).Active, 1);
  CHECK_EQ(Buildings.Levels[0], 1);
  World.Build(1);
  CHECK_EQ(World.Projects(Town).Active, -1);
  CHECK_EQ(Buildings.Levels[0], 1);
  World.Build(2);
  CHECK_EQ(Buildings.Levels[0], 2);
  CHECK(Buildings.Queue.empty());
}

TEST_CASE("Housing - a city's line takes a ticket for each project and level, "
          "and the hash follows it") {
  TownWorld World;
  const entt::entity Town = World.Found();
  LineUp(&World, Town);
  auto& Buildings = World.Registry.get<CityBuildingsComponent>(Town);
  CHECK_EQ(Buildings.NextTicket, 0);
  REQUIRE(FundLevel(&Buildings, 0, kFunder));
  World.Factory.Apply(StartCityProjectCommand(1, "walls"));
  CHECK_EQ(Buildings.NextTicket, 2);
  CHECK_EQ(Buildings.Queue[0].Ticket, 0);
  CHECK_EQ(World.Projects(Town).QueuedAt, std::vector<int64_t>{1});
  const uint64_t Before = HashSimulation(World.Registry);
  ++Buildings.NextTicket;
  CHECK_NE(HashSimulation(World.Registry), Before);
}

TEST_CASE("Housing - a queued project the player can't afford, or the city "
          "can't build, joins no queue") {
  TownWorld World;
  const entt::entity Town = World.Found();
  World.Select(Town);
  World.Projects(Town).Available.push_back(
      {"palace", "BUILD PALACE", 10, 0, int64_t{1} << 40});
  World.Factory.Apply(StartCityProjectCommand(1, "housing"));
  World.Factory.Apply(StartCityProjectCommand(1, "palace", true));
  World.Factory.Apply(StartCityProjectCommand(1, "castle", true));
  CHECK(World.Projects(Town).Queued.empty());
}

TEST_CASE("Housing - the player is sent their city's queue") {
  TownWorld World;
  const entt::entity Town = World.Found();
  World.Select(Town);
  World.Projects(Town).Available.push_back({"walls", "BUILD WALLS", 10, 0, 0});
  World.Factory.Apply(StartCityProjectCommand(1, "housing"));
  World.Factory.Apply(StartCityProjectCommand(1, "walls", true));
  World.Factory.SendCityProjects();
  const std::vector<CityProjectsEvent> Sent = World.Inbox.TakeProjects();
  REQUIRE_EQ(Sent.size(), 1u);
  CHECK_EQ(Sent[0].Queued, std::vector<int32_t>{1});
}

TEST_CASE("Housing - nothing is built for a player with no city on their "
          "tab, in another's city, or for a project the city lacks") {
  TownWorld World;
  const entt::entity Theirs = World.Found(Vec3(0.f, 1.f, 0.f), 2);
  World.Factory.Apply(StartCityProjectCommand(1, "housing"));
  CHECK_EQ(World.Projects(Theirs).Active, -1);

  // selected by player 1, but player 2's
  World.Select(Theirs);
  World.Factory.Apply(StartCityProjectCommand(1, "housing"));
  CHECK_EQ(World.Projects(Theirs).Active, -1);

  const entt::entity Mine = World.Found(Vec3(5.f, 1.f, 0.f));
  World.Select(Mine);
  World.Factory.Apply(StartCityProjectCommand(1, "castle"));
  CHECK_EQ(World.Projects(Mine).Active, -1);
}

TEST_CASE("Housing - the player is sent their tab city's capacity, and its "
          "projects as they progress") {
  TownWorld World;
  const entt::entity Town = World.Found();
  World.Select(Town);
  World.Factory.SendCityPopulations();
  World.Factory.SendCityProjects();
  CHECK_EQ(World.Inbox.TakeCapacities(), std::vector<int32_t>{500});
  std::vector<CityProjectsEvent> Sent = World.Inbox.TakeProjects();
  REQUIRE_EQ(Sent.size(), 1u);
  CHECK(Sent[0].Projects == std::vector<CityProjectSpec>{Housing()});
  CHECK_EQ(Sent[0].Active, -1);

  World.Factory.SendCityProjects();
  CHECK(World.Inbox.TakeProjects().empty());

  World.Factory.Apply(StartCityProjectCommand(1, "housing"));
  World.Build(kHousingPoints / 2);
  World.Factory.SendCityProjects();
  Sent = World.Inbox.TakeProjects();
  REQUIRE_EQ(Sent.size(), 1u);
  CHECK_EQ(Sent[0].Active, 0);
  CHECK_EQ(Sent[0].Percent, 50);

  World.Build(kHousingPoints / 2);
  World.Factory.SendCityPopulations();
  World.Factory.SendCityProjects();
  CHECK_EQ(World.Inbox.TakeCapacities(), std::vector<int32_t>{750});
  Sent = World.Inbox.TakeProjects();
  REQUIRE_EQ(Sent.size(), 1u);
  CHECK_EQ(Sent[0].Active, -1);
}

// ---------------------------------------------------------- the renderer

TEST_CASE("Housing - the renderer keeps a city's zone as a ribbon round it "
          "and a transform for each house") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  const auto City = static_cast<entt::entity>(0x5EED);
  RS.RenderQueue->Enqueue(CreateSceneNodeEvent(City, "zone", Vec3::Zero()));
  const CityLayout Layout =
      LayOutCity(Vec3(0.f, 1.f, 0.f), Vec3::UnitY(), 0.03f, 5, nullptr);
  RS.RenderQueue->Enqueue(
      UpdateCityZoneEvent(City, Layout.Outline, Layout.Houses, "house.gltf"));
  RS.RenderQueue->Dispatch();
  const UnitRenderObjects* Objects = TestScene().GetUnitRenderObjects(City);
  REQUIRE(Objects != nullptr);
  CHECK_EQ(Objects->Zone.Ribbon.size(), Layout.Outline.size() * 2);
  CHECK_EQ(Objects->Zone.Houses.size(), 5u);
  CHECK_EQ(Objects->Zone.HouseMesh, "house.gltf");
  CHECK(RS.FindMesh("house.gltf") != nullptr);

  // a mesh that can't be loaded draws no houses
  RS.RenderQueue->Enqueue(UpdateCityZoneEvent(City, Layout.Outline,
                                              Layout.Houses, "nowhere.gltf"));
  RS.RenderQueue->Dispatch();
  CHECK(TestScene().GetUnitRenderObjects(City)->Zone.HouseMesh.empty());
  RS.RenderQueue->Enqueue(DestroyUnitRenderObjectsEvent(City));
  RS.RenderQueue->Dispatch();
}

TEST_CASE("Housing - houses in view are drawn brown for every viewer, "
          "alongside the units") {
  OrbitCamera Camera;
  Camera.SetClipDistances(1.f, 100.f);
  Camera.SetDistanceLimits(1.f, 50.f);
  Camera.Init(Vec3::Zero(), 10.f);
  const ViewFrustum Frustum =
      ViewFrustum::FromViewProjection(Camera.ViewProjection(1.5f));

  LoadedMesh House;
  House.BoundsMin = Vec3(-0.1f, 0.f, -0.1f);
  House.BoundsMax = Vec3(0.1f, 0.2f, 0.1f);
  const std::unordered_map<std::string, LoadedMesh> Meshes = {
      {"house.gltf", House}};
  UnitRenderObjects City;
  City.OwnerId = 3.f;
  City.Zone.HouseMesh = "house.gltf";
  City.Zone.Houses = {Mat4::FromTransform(Vec3::Zero(), Quat(), 1.f),
                      Mat4::FromTransform(Vec3(1.f, 0.f, 0.f), Quat(), 1.f),
                      // behind the camera
                      Mat4::FromTransform(Vec3(0.f, 0.f, 50.f), Quat(), 1.f)};
  const std::unordered_map<entt::entity, UnitRenderObjects> Units = {
      {static_cast<entt::entity>(1), City}};

  UnitInstanceBatches Batches;
  CollectUnitInstances(Units, Meshes, Frustum, &Batches);
  REQUIRE_EQ(Batches["house.gltf"].size(), 2u);
  for (const UnitInstance& Instance : Batches["house.gltf"]) {
    CHECK_EQ(Instance.ColourAndOwner[3], -1.f);
    CHECK_LE(Instance.ColourAndOwner[0], SceneColours::kHouse.R);
    CHECK_GT(Instance.ColourAndOwner[0], Instance.ColourAndOwner[2]);
  }
}

TEST_CASE("Housing - a city with no mesh keeps its banner, pinned where it "
          "is drawn, and a banner with nothing drawn is left out") {
  UnitRenderObjects City;
  City.Position = Vec3(0.f, 1.f, 0.f);
  const auto Drawn = static_cast<entt::entity>(1);
  const std::unordered_map<entt::entity, UnitRenderObjects> Units = {
      {Drawn, City}};
  UnitBanner Mine;
  Mine.Entity = Drawn;
  Mine.Position = Vec3(5.f, 5.f, 5.f);
  UnitBanner Gone;
  Gone.Entity = static_cast<entt::entity>(2);

  const std::vector<UnitBanner> Pinned = PinBanners({Mine, Gone}, Units);
  REQUIRE_EQ(Pinned.size(), 1u);
  CHECK(Pinned[0].Entity == Drawn);
  CHECK(Pinned[0].Position == City.Position);
}

TEST_CASE("Housing - a city with no mesh still takes the selected colour, "
          "which shows its zone line") {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  const auto City = static_cast<entt::entity>(0x5EEE);
  RS.RenderQueue->Enqueue(CreateSceneNodeEvent(City, "zone", Vec3::Zero()));
  RS.RenderQueue->Enqueue(ChangeEntMaterialEvent(City, "RED_UNIT"));
  RS.RenderQueue->Dispatch();
  CHECK_EQ(TestScene().GetUnitRenderObjects(City)->Material, "RED_UNIT");
  RS.RenderQueue->Enqueue(ChangeEntMaterialEvent(City, "WHITE"));
  RS.RenderQueue->Dispatch();
  CHECK_EQ(TestScene().GetUnitRenderObjects(City)->Material, "WHITE");
  RS.RenderQueue->Enqueue(DestroyUnitRenderObjectsEvent(City));
  RS.RenderQueue->Dispatch();
}

// ----------------------------------------------------------- the tab UI

TEST_CASE("City management tab - the population total shows out of the "
          "city's capacity") {
  ProjectsWorld World;
  World.Tab.ShowPopulation({40, 20, 5, 10, 25}, 500);
  CHECK_EQ(World.Find("city_tab_population_total")->Caption, "100 / 500");
  World.Tab.ShowPopulation({40, 20, 5, 10, 25});
  CHECK_EQ(World.Find("city_tab_population_total")->Caption, "100");
}

TEST_CASE("City management tab - the projects window has a line for each "
          "project, its button starting it, replaced by its bar while it is "
          "under way and back once it is done") {
  ProjectsWorld World;
  World.Tab.ShowProjects(CityProjectsEvent({Housing()}, -1, 0));
  const UiElement* Button = World.Find("city_project_0");
  const UiElement* Bar = World.Find("city_project_bar_0");
  REQUIRE(Button != nullptr);
  REQUIRE(Bar != nullptr);
  CHECK_FALSE(Button->Visible);
  REQUIRE_FALSE(Button->Children.empty());
  CHECK_EQ(Overlays().GetModel().Find(Button->Children[0])->Caption,
           "BUILD HOUSING (20 pts)");

  World.Press("city_tab_projects");
  CHECK(World.Find("city_project_0")->Visible);
  CHECK_FALSE(World.Find("city_project_bar_0")->Visible);
  // on the button's line, inside the window
  const UiElement* Window = World.Find("city_projects_window");
  CHECK(Bar->Left == doctest::Approx(Button->Left));
  CHECK_LT(Bar->Top, Button->Top + Button->Height);
  CHECK_GT(Bar->Top + Bar->Height, Button->Top);
  CHECK_LT(Bar->Left + Bar->Width, Window->Left + Window->Width);

  World.Press("city_project_0");
  CHECK_EQ(World.Started, std::vector<std::string>{"housing"});
  // the button stays until the city says it has started
  CHECK(World.Find("city_project_0")->Visible);

  // half way, the bar is half full, in the button's place
  World.Tab.ShowProjects(CityProjectsEvent({Housing()}, 0, 50));
  CHECK_FALSE(World.Find("city_project_0")->Visible);
  CHECK(World.Find("city_project_bar_0")->Visible);
  const UiElement* Fill = World.Find("city_project_bar_0_fill");
  REQUIRE(Fill != nullptr);
  CHECK_EQ(Fill->Width, doctest::Approx(Bar->Width * 0.5f).epsilon(0.01));

  // done: the button back
  World.Tab.ShowProjects(CityProjectsEvent({Housing()}, -1, 0));
  CHECK(World.Find("city_project_0")->Visible);
  CHECK_FALSE(World.Find("city_project_bar_0")->Visible);

  // under way while the window is closed: the bar when it opens again
  World.Press("city_projects_close");
  World.Tab.ShowProjects(CityProjectsEvent({Housing()}, 0, 10));
  CHECK_FALSE(World.Find("city_project_bar_0")->Visible);
  World.Press("city_tab_projects");
  CHECK_FALSE(World.Find("city_project_0")->Visible);
  CHECK(World.Find("city_project_bar_0")->Visible);

  World.Tab.ShowFor(std::nullopt);
  CHECK_FALSE(World.Find("city_project_0")->Visible);
  CHECK_FALSE(World.Find("city_project_bar_0")->Visible);
}

TEST_CASE("City management tab - a queued project shows an empty bar with "
          "its place in the queue to the right") {
  ProjectsWorld World;
  World.Press("city_tab_projects");
  const CityProjectSpec Walls{"walls", "BUILD WALLS", 60, 0};
  CityProjectsEvent City({Housing(), Walls, {"keep", "BUILD KEEP", 80, 0}}, 0,
                         30);
  City.Queued = {2, 1};
  World.Tab.ShowProjects(City);
  CHECK_FALSE(World.Find("city_project_1")->Visible);
  CHECK(World.Find("city_project_bar_1")->Visible);
  CHECK_EQ(World.Find("city_project_bar_1_fill")->Width, doctest::Approx(0.f));
  const UiElement* Second = World.Find("city_project_number_1");
  const UiElement* First = World.Find("city_project_number_2");
  REQUIRE(Second != nullptr);
  REQUIRE(First != nullptr);
  CHECK(Second->Visible);
  CHECK_EQ(Second->Caption, "#2");
  CHECK_EQ(First->Caption, "#1");
  const UiElement* Bar = World.Find("city_project_bar_1");
  // the text's left is across the box it is on
  const UiElement* Box = World.Find("city_projects_box");
  REQUIRE(Box != nullptr);
  CHECK_GE(Second->Left + Box->Left, Bar->Left + Bar->Width - 1e-4f);
  // the one under way has no place in the queue
  CHECK_FALSE(World.Find("city_project_number_0")->Visible);

  // out of the queue: the button back
  City.Queued = {};
  World.Tab.ShowProjects(City);
  CHECK(World.Find("city_project_1")->Visible);
  CHECK_FALSE(World.Find("city_project_bar_1")->Visible);
  CHECK_FALSE(World.Find("city_project_number_1")->Visible);
}

TEST_CASE("City management tab - a project pressed with shift is queued") {
  ProjectsWorld World;
  World.Press("city_tab_projects");
  World.Tab.ShowProjects(CityProjectsEvent({Housing()}, -1, 0));
  World.Inbox.Enqueue(CityProjectPressedCommand{0, true});
  World.Inbox.Dispatch();
  CHECK_EQ(World.Started, std::vector<std::string>{"housing"});
  CHECK_EQ(World.Queued, std::vector<bool>{true});
}

TEST_CASE("City management tab - a city with fewer projects hides the "
          "lines it doesn't use, and a press on one starts nothing") {
  ProjectsWorld World;
  World.Press("city_tab_projects");
  World.Tab.ShowProjects(CityProjectsEvent(
      {Housing(), {"walls", "BUILD WALLS", 60, 0}}, -1, 0));
  CHECK(World.Find("city_project_1")->Visible);
  World.Tab.ShowProjects(CityProjectsEvent({Housing()}, -1, 0));
  CHECK(World.Find("city_project_0")->Visible);
  CHECK_FALSE(World.Find("city_project_1")->Visible);

  World.Inbox.Enqueue(CityProjectPressedCommand{1});
  World.Inbox.Dispatch();
  CHECK(World.Started.empty());
}

// ------------------------------------------------------- the construction

TEST_CASE("Housing - a city with nothing to build has an empty construction "
          "line, even without buildings or projects") {
  CHECK(ConstructionLine(nullptr, nullptr).empty());
  TownWorld World;
  const entt::entity Town = World.Found();
  LineUp(&World, Town);
  CHECK(ConstructionLine(&World.Registry.get<CityBuildingsComponent>(Town),
                         &World.Projects(Town))
            .empty());
}

TEST_CASE("Housing - the construction line is what is being built, then "
          "what waits in the order it joined, and a level opened to "
          "investors is not on it") {
  TownWorld World;
  const entt::entity Town = World.Found();
  LineUp(&World, Town);
  auto& Buildings = World.Registry.get<CityBuildingsComponent>(Town);
  REQUIRE(FundLevel(&Buildings, 0, kFunder));
  World.Factory.Apply(StartCityProjectCommand(1, "walls"));
  REQUIRE(OpenLevel(&Buildings, 0));
  // the level was first, 2 points of which are half done
  Buildings.QueueDone = kWorkPerUnit;
  const std::vector<ConstructionItem> Line =
      ConstructionLine(&Buildings, &World.Projects(Town));
  REQUIRE_EQ(Line.size(), 2u);
  CHECK_EQ(Line[0].Label, "mill");
  CHECK_FALSE(Line[0].Project);
  CHECK_EQ(Line[0].Funders, std::vector<Stake>{kFunder});
  CHECK_EQ(Line[0].Percent, 50);
  CHECK_EQ(Line[1].Label, "BUILD WALLS");
  CHECK(Line[1].Project);
  CHECK_EQ(Line[1].Percent, 0);
  CHECK_EQ(Buildings.Open.size(), 1u);
}

TEST_CASE("Housing - a project under way heads the construction line, with "
          "how far it is, and the levels wait behind it") {
  TownWorld World;
  const entt::entity Town = World.Found();
  LineUp(&World, Town);
  World.Factory.Apply(StartCityProjectCommand(1, "walls"));
  auto& Buildings = World.Registry.get<CityBuildingsComponent>(Town);
  REQUIRE(FundLevel(&Buildings, 0, kFunder));
  World.Projects(Town).Done = World.Projects(Town).Needed / 4;
  const std::vector<ConstructionItem> Line =
      ConstructionLine(&Buildings, &World.Projects(Town));
  REQUIRE_EQ(Line.size(), 2u);
  CHECK(Line[0].Project);
  CHECK_EQ(Line[0].Percent, 25);
  CHECK_FALSE(Line[1].Project);
  CHECK_EQ(Line[1].Percent, 0);
}

TEST_CASE("Housing - a ground line runs from one end to the other in the "
          "steps asked for, and a step count under one is one") {
  const Vec3 From(0.f, 0.f, 0.f);
  const Vec3 To(4.f, 0.f, 0.f);
  const std::vector<GroundPoint> Line = GroundLine(From, To, 4, nullptr);
  REQUIRE_EQ(Line.size(), 5u);
  CHECK_EQ(Line.front().Position.x, doctest::Approx(0.f));
  CHECK_EQ(Line[2].Position.x, doctest::Approx(2.f));
  CHECK_EQ(Line.back().Position.x, doctest::Approx(4.f));
  CHECK_EQ(GroundLine(From, To, 0, nullptr).size(), 2u);
  CHECK_EQ(GroundLine(From, To, -3, nullptr).size(), 2u);
}

TEST_CASE("Housing - a ground line over the globe stands on the ground "
          "between its ends, not through it") {
  const Globe& World = TestGlobe();
  const Vec3 From = World.GetTileSurfacePosition(0);
  const Vec3 To =
      World.GetTileSurfacePosition(World.GetTile(0).GetNeighbor(0));
  const std::vector<GroundPoint> Line = GroundLine(From, To, 4, &World);
  REQUIRE_EQ(Line.size(), 5u);
  const float Lowest = World.GetRadius() * 0.95f;
  const float Highest = World.GetRadius() * (1.f + Globe::kHeightScale);
  for (const GroundPoint& Point : Line) {
    const float Out = Distance(Point.Position, World.GetCenter());
    CHECK_GE(Out, Lowest);
    CHECK_LE(Out, Highest);
  }
}

// ----------------------------------------------------- a zone by the sea

namespace {
bool IsSeaTile(const Globe& World, uint32_t Tile) {
  return World.GetTile(Tile).GetBiome() == BiomeType::Ocean;
}

// how far apart two neighbouring tiles of World stand
float TileSpacing(const Globe& World) {
  return Distance(World.GetTile(0).GetCenter(),
                  World.GetTile(World.GetTile(0).GetNeighbor(0)).GetCenter()) *
         World.GetRadius();
}

// whether a dense look over the disc of Radius round Middle finds sea
bool SeaIn(const Globe& World, const Vec3& Middle, const Vec3& Up,
           float Radius) {
  const Vec3 Across = Up.Perpendicular();
  const Vec3 Along = Up.Cross(Across).Normalised();
  for (int X = -8; X <= 8; ++X) {
    for (int Y = -8; Y <= 8; ++Y) {
      if (X * X + Y * Y > 64) continue;
      const Vec3 Point = Middle + Across * (Radius * X / 8.f) +
                         Along * (Radius * Y / 8.f);
      if (IsSeaTile(World, World.FindTileAt(Point - World.GetCenter()))) {
        return true;
      }
    }
  }
  return false;
}

// where a city founded on Tile stands, and the way up there
Vec3 Founding(const Globe& World, uint32_t Tile) {
  return World.GetTileSurfacePosition(Tile) + World.GetCenter();
}
}  // namespace

TEST_CASE("Housing - a zone by the sea is pushed back onto the land, at its "
          "full size, and touches the sea") {
  const Globe& World = TestGlobe();
  const float Radius = TileSpacing(World) * 1.5f;
  int Pushed = 0;
  for (uint32_t Id = 0; Id < World.GetTileCount(); ++Id) {
    if (IsSeaTile(World, Id)) continue;
    const Vec3 Up = World.GetTile(Id).GetCenter();
    const Vec3 At = Founding(World, Id);
    if (!SeaIn(World, At, Up, Radius)) continue;
    const ZoneFit Fit = FitZone(At, Up, Radius, World);
    if (Fit.Radius == Radius) {
      CHECK_FALSE(SeaIn(World, Fit.Middle, Up, Fit.Radius));
      CHECK_NE(Distance(Fit.Middle, At), 0.f);
      CHECK(Fit.Coast);
      ++Pushed;
    }
  }
  CHECK_GT(Pushed, 0);
}

TEST_CASE("Housing - a zone with no sea in it stays where it was, and is "
          "on the coast only where it touches the sea") {
  // the shared globe is too coarse to have land two tiles from the sea
  Globe World;
  World.Generate(8, 1234);
  const float Radius = TileSpacing(World) * 0.1f;
  int Dry = 0;
  int Inland = 0;
  for (uint32_t Id = 0; Id < World.GetTileCount(); ++Id) {
    if (IsSeaTile(World, Id)) continue;
    const ::Tile& Here = World.GetTile(Id);
    const Vec3 At = Founding(World, Id);
    if (SeaIn(World, At, Here.GetCenter(), Radius)) continue;
    const ZoneFit Fit = FitZone(At, Here.GetCenter(), Radius, World);
    CHECK(Fit.Middle == At);
    CHECK_EQ(Fit.Radius, Radius);
    ++Dry;
    // so small a zone stays on its tile: it touches the sea if the tile does
    bool Shore = false;
    for (uint8_t i = 0; i < Here.GetNeighborCount(); ++i) {
      Shore = Shore || IsSeaTile(World, Here.GetNeighbor(i));
    }
    CHECK_EQ(Fit.Coast, Shore);
    if (!Shore) ++Inland;
  }
  CHECK_GT(Dry, 0);
  CHECK_GT(Inland, 0);
}

TEST_CASE("Housing - a zone too big for the land it is on is shrunk until "
          "it fits, or to the least there is, round the city") {
  const Globe& World = TestGlobe();
  const float Radius = TileSpacing(World) * 4.f;
  int Shrunk = 0;
  for (uint32_t Id = 0; Id < World.GetTileCount(); ++Id) {
    if (IsSeaTile(World, Id)) continue;
    const Vec3 Up = World.GetTile(Id).GetCenter();
    const Vec3 At = Founding(World, Id);
    const ZoneFit Fit = FitZone(At, Up, Radius, World);
    CHECK_LE(Fit.Radius, Radius);
    CHECK_GT(Fit.Radius, 0.f);
    if (Fit.Radius < Radius) ++Shrunk;
    // either dry, or no smaller zone was left to try
    if (SeaIn(World, Fit.Middle, Up, Fit.Radius)) {
      CHECK(Fit.Middle == At);
      CHECK_LT(Fit.Radius, Radius * 0.2f);
    }
  }
  CHECK_GT(Shrunk, 0);
}

TEST_CASE("Housing - fitting a zone twice gives the same answer") {
  const Globe& World = TestGlobe();
  const float Radius = TileSpacing(World) * 2.f;
  for (uint32_t Id = 0; Id < World.GetTileCount(); Id += 7) {
    const Vec3 Up = World.GetTile(Id).GetCenter();
    const Vec3 At = Founding(World, Id);
    const ZoneFit A = FitZone(At, Up, Radius, World);
    const ZoneFit B = FitZone(At, Up, Radius, World);
    CHECK(A.Middle == B.Middle);
    CHECK_EQ(A.Radius, B.Radius);
    CHECK_EQ(A.Coast, B.Coast);
  }
}

TEST_CASE("Housing - a founded city may have a port exactly where its zone "
          "touches the sea") {
  DetachedRenderQueue NoRenderer;
  SimulationLinks Links = NoRenderer.Links();
  Links.World = &TestGlobe();
  WorldManager WM(Links);
  REQUIRE_GT(QueuePopulation(&WM, 1, "city", 60, 5), 0);
  WM.Step();
  int Coastal = 0;
  for (auto [City, Zone, Buildings, At] :
       WM.GetRegistry()
           .view<const CityZoneComponent, const CityBuildingsComponent,
                 const TransformComponent>()
           .each()) {
    const ZoneFit Fit =
        FitZone(At.Position, At.Up,
                ZoneRadius(Zone.Spec, Zone.BaseCapacity, Zone.BaseCapacity),
                TestGlobe());
    for (std::size_t i = 0; i < Buildings.Buildings.size(); ++i) {
      if (!Buildings.Buildings[i].Coastal) continue;
      CHECK_EQ(Buildings.MaxLevels[i], Fit.Coast ? kNoLevelCap : 0);
    }
    // the city keeps the zone the fit gave it
    CHECK(Zone.Middle == Fit.Middle);
    CHECK_EQ(Zone.Radius, Fit.Radius);
    if (Fit.Coast) ++Coastal;
  }
  CHECK_GT(Coastal, 0);
}
