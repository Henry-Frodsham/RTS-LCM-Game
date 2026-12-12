// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <limits>
#include <numeric>
#include <optional>
#include <utility>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "DetachedRenderQueue.h"
#include "TestGlobe.h"
#include "TestPlayerInbox.h"
#include "TestResources.h"
#include "core/ErrorReporter.h"
#include "core/EventBus.h"
#include "core/EventQueue.h"
#include "input/ActionCommand.h"
#include "net/CommandCodec.h"
#include "render/RenderSystem.h"
#include "sim/CityJobs.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/ECSHelper.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "ui/CityManagementTab.h"
#include "ui/OverlayController.h"

// a city's jobs: how its slots are shared out by the land round it, how its
// people fill them in priority order, what the filled ones bring in and the
// security they keep, how a blueprint sets them, and the JOBS window

namespace {
constexpr std::size_t kForest = static_cast<std::size_t>(BiomeType::Forest);
constexpr auto kMountain = static_cast<std::size_t>(BiomeType::Mountain);
constexpr auto kUnskilled = static_cast<std::size_t>(SocialClass::Unskilled);
constexpr auto kGarrison = static_cast<std::size_t>(SocialClass::Garrison);
// a minute of 0.05 second ticks
constexpr int kTicksPerMinute = 1200;

JobSpec Job(const char* Name, SocialClass Class) {
  JobSpec Spec;
  Spec.Name = Name;
  Spec.Label = Name;
  Spec.Class = Class;
  // as a blueprint reads it: a rate for every good, if only none
  Spec.PerMinute = Spec.Inputs = Spec.Upkeep = Rates();
  return Spec;
}

// 20 slots: 4 guards, then lumberjacks on forest and miners on mountain. a
// lumberjack cuts a wood a minute, a miner half an iron, a guard keeps 3
// security
JobsSpec TestSpec() {
  JobsSpec Spec;
  Spec.Slots = 20;
  Spec.Rings = 1;
  JobSpec Guard = Job("guard", SocialClass::Garrison);
  Guard.Fixed = 4;
  Guard.Security = 3;
  JobSpec Lumberjack = Job("lumberjack", SocialClass::Unskilled);
  Lumberjack.Weights[kForest] = 1;
  Lumberjack.PerMinute = Rates({{kWood, 100}});
  JobSpec Miner = Job("miner", SocialClass::Unskilled);
  Miner.Weights[kMountain] = 1;
  Miner.PerMinute = Rates({{kIron, 50}});
  Spec.Jobs = {Guard, Lumberjack, Miner};
  return Spec;
}

BiomeCounts Land(int32_t Forest, int32_t Mountain) {
  BiomeCounts Counts{};
  Counts[kForest] = Forest;
  Counts[kMountain] = Mountain;
  return Counts;
}

int32_t Sum(const std::vector<int32_t>& Counts) {
  return std::accumulate(Counts.begin(), Counts.end(), int32_t{0});
}

ClassCounts Heads(int32_t Unskilled, int32_t Garrison) {
  ClassCounts Counts{};
  Counts[kUnskilled] = Unskilled;
  Counts[kGarrison] = Garrison;
  return Counts;
}

// a city of Unskilled and Garrison heads working TestSpec's jobs on Tiles,
// each worked First, so they fill in priority order whatever they're worth
entt::entity City(entt::registry* Registry, int32_t Unskilled,
                  int32_t Garrison, const BiomeCounts& Tiles) {
  // placed, as every city is, so the state hash sees it
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Vec3::UnitY(), Vec3::UnitY());
  CityPopulationComponent People;
  People.Heads = Heads(Unskilled, Garrison);
  Registry->emplace<CityPopulationComponent>(Entity, People);
  Registry->emplace<CityStockComponent>(Entity, StartingStock(TestGoods()));
  CityJobsComponent& Jobs = Registry->emplace<CityJobsComponent>(
      Entity, StartingJobs(TestSpec(), Tiles));
  std::fill(Jobs.Modes.begin(), Jobs.Modes.end(), JobMode::First);
  return Entity;
}

void Work(entt::registry* Registry, int Ticks) {
  for (int i = 0; i < Ticks; ++i) {
    WorkJobs(Registry);
  }
}

// TestSpec as a blueprint's JSON
std::string TestJobs() {
  return R"(, "jobs": { "slots": 20, "rings": 1, "list": [
      { "name": "guard", "label": "guard", "class": "garrison", "fixed": 4,
        "security": 3, "mode": "auto" },
      { "name": "lumberjack", "label": "lumberjack", "class": "unskilled",
        "weights": { "Forest": 1 }, "per_minute": { "wood": 1 } },
      { "name": "miner", "label": "miner", "class": "unskilled",
        "weights": { "Mountain": 1 }, "per_minute": { "iron": 0.5 } } ] })";
}

// a catalogue with one city with Jobs (JSON), or the reason it was refused
std::optional<EntityCatalogue> CatalogueWith(const std::string& Jobs,
                                             std::string* Why,
                                             const char* Archetype = "city") {
  const std::string Stats =
      std::string(Archetype) == "city"
          ? R"("units_per_minute": 0, "population": { "start": 100,
      "seconds_per_person": 10, "mix": { "unskilled": 75,
      "garrison": 25 } })"
          : R"("mesh": "unit.gltf", "health": 1, "range": 0, "power": 0,
      "speed": 1)";
  const std::string Json = R"({ "destroy_label": "DES", )" +
                           TestGoodsJson() + R"(
    "found_without_selection": [ "town" ],
    "blueprints": [ { "name": "town", "label": "TOWN", "archetype": ")" +
                           std::string(Archetype) + R"(",
      "biomes": [ "Plains", "Forest", "Mountain" ],
      "pick_radius": 0.02, "pick_height": 0.03, )" + Stats + Jobs +
                           "} ] }";
  return EntityCatalogue::Parse(Json, Why);
}

std::string Refusal(const std::string& Jobs, const char* Archetype = "city") {
  std::string Why;
  CHECK_FALSE(CatalogueWith(Jobs, &Why, Archetype).has_value());
  return Why;
}

// TestJobs with its guard's line (the first job) swapped for Guard
std::string WithGuard(const std::string& Guard) {
  return R"(, "jobs": { "slots": 20, "rings": 1, "list": [ )" + Guard +
         " ] }";
}

bool Says(const std::string& Why, const std::string& Part) {
  const bool Found = Why.find(Part) != std::string::npos;
  if (!Found) MESSAGE(Why);
  return Found;
}

// a simulation founding towns with TestJobs, with player 1's inbox and no
// renderer, on the test globe or none
struct TownWorld {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory;
  TestPlayerInbox Inbox;

  explicit TownWorld(const Globe* World = nullptr)
      : Factory(&Registry, &Reporter, {&NoRenderer.Queue, World}) {
    std::string Why;
    const std::optional<EntityCatalogue> Catalogue =
        CatalogueWith(TestJobs(), &Why);
    REQUIRE_MESSAGE(Catalogue.has_value(), Why);
    Factory.SetCatalogue(*Catalogue);
    Inbox.RegisterWith(&Factory, 1);
  }

  entt::entity Found(const Vec3& At) {
    SpawnBlueprintCommand Town("town", "n", "e", At, At.Normalised(),
                               BiomeType::Plains, 1);
    const entt::entity Entity = Factory.SpawnFromBlueprint(Town);
    const bool Placed = Entity != entt::null;
    REQUIRE(Placed);
    return Entity;
  }

  CityJobsComponent& Jobs(entt::entity Town) {
    return Registry.get<CityJobsComponent>(Town);
  }

  void Select(entt::entity Entity) {
    const Vec3 Above =
        Registry.get<TransformComponent>(Entity).Position + Vec3::UnitY();
    Factory.Apply(
        SelectAtCursorCommand(1, SimRay(Above, -Vec3::UnitY()), false));
    Inbox.TakeSelectionResults();
  }
};

// ---------------------------------------------------------------- the UI

OverlayController& Overlays() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  return *RS.GetOverlayController();
}

int NextThreadNumber() {
  static int Next = 960;
  return Next++;
}

// a tab wired to an instance's inbox as GameInstance wires it, its buttons
// pressed as the main thread presses them
struct JobsWorld {
  int Thread = NextThreadNumber();
  EventBus Bus;
  EventQueue Inbox{&Bus};
  CityManagementTab Tab{Thread};
  // each job's mode set, and to what, as a press asked
  std::vector<std::pair<std::string, JobMode>> Set;

  JobsWorld() {
    Tab.Listen(Bus, &Inbox, nullptr, {},
               [this](const std::string& Job, JobMode Mode) {
                 Set.emplace_back(Job, Mode);
               });
  }

  const UiElement& Find(const std::string& Name) const {
    const UiElement* Found =
        Overlays().GetModel().Find(Name + "_" + std::to_string(Thread));
    REQUIRE(Found != nullptr);
    return *Found;
  }

  void Press(const std::string& Name) {
    const UiElement& Box = Find(Name);
    const float X = Box.Left + Box.Width * 0.5f;
    const float Y = Box.Top + Box.Height * 0.5f;
    OverlayController& Control = Overlays();
    Control.OverlayPressedCheck(PressActionCommand(
        ActionContext(X, Y, true, Thread, nullptr), false));
    Control.OverlayPressedCheck(PressActionCommand(
        ActionContext(X, Y, false, Thread, nullptr), true));
    Inbox.Dispatch();
  }
};

// three jobs, worked first, as worth says and not at all, and 25 unskilled
// and 7 nobles out of work
CityJobsEvent Report(int32_t Security) {
  ClassCounts Idle{};
  Idle[kUnskilled] = 25;
  Idle[static_cast<std::size_t>(SocialClass::Noble)] = 7;
  return CityJobsEvent({{"guard", "Guard", 10, JobMode::First, 10},
                        {"hunter", "Hunter", 15, JobMode::Auto, 12},
                        {"miner", "Miner", 50, JobMode::Off, 0}},
                       Idle, Security);
}
}  // namespace

// ------------------------------------------------------------ the slots

TEST_CASE("Jobs - fixed slots come first, and the rest are shared by each "
          "job's weight over the land") {
  // 16 left: a quarter forest, three quarters mountain
  CHECK_EQ(JobSlots(TestSpec(), Land(1, 3)), std::vector<int32_t>{4, 4, 12});
  CHECK_EQ(JobSlots(TestSpec(), Land(5, 0)), std::vector<int32_t>{4, 16, 0});
}

TEST_CASE("Jobs - shares that don't come out whole give their slots to the "
          "largest remainders, and every slot is handed out") {
  // 16 shared three ways evenly: 5 each, the one left to the earliest
  JobsSpec Spec = TestSpec();
  JobSpec Hunter = Job("hunter", SocialClass::Garrison);
  Hunter.Weights[kForest] = 1;
  Spec.Jobs.push_back(Hunter);
  CHECK_EQ(JobSlots(Spec, Land(1, 1)), std::vector<int32_t>{4, 6, 5, 5});
  // 16 * 2/7 = 4.57, 16 * 5/7 = 11.43: the larger remainder wins
  CHECK_EQ(JobSlots(TestSpec(), Land(2, 5)), std::vector<int32_t>{4, 5, 11});
  for (int32_t Forest = 0; Forest < 9; ++Forest) {
    CHECK_EQ(Sum(JobSlots(Spec, Land(Forest, 9 - Forest))), 20);
  }
}

TEST_CASE("Jobs - land nothing weighs on leaves only the fixed slots, and "
          "fixed slots never come to more than the city's") {
  BiomeCounts Ocean{};
  Ocean[static_cast<std::size_t>(BiomeType::Ocean)] = 7;
  CHECK_EQ(JobSlots(TestSpec(), Ocean), std::vector<int32_t>{4, 0, 0});
  CHECK_EQ(JobSlots(TestSpec(), Land(0, 0)), std::vector<int32_t>{4, 0, 0});

  JobsSpec Few = TestSpec();
  Few.Slots = 3;
  CHECK_EQ(JobSlots(Few, Land(1, 1)), std::vector<int32_t>{3, 0, 0});
  Few.Slots = -5;
  CHECK_EQ(JobSlots(Few, Land(1, 1)), std::vector<int32_t>{0, 0, 0});
}

TEST_CASE("Jobs - negative land or weights count as none") {
  JobsSpec Spec = TestSpec();
  Spec.Jobs[2].Weights[kForest] = -4;
  CHECK_EQ(JobSlots(Spec, Land(3, -2)), std::vector<int32_t>{4, 16, 0});
}

TEST_CASE("Jobs - the game's city of 100 has 75 jobs on any land, guards and "
          "hunters for its garrison, makers for its skilled, and gatherers, "
          "miners and lumberjacks for its unskilled, by the land") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  // its slots with the people it starts with (ConstructionTests.cpp)
  JobsSpec Spec = Game->Find("city")->Jobs;
  REQUIRE_EQ(Game->Find("city")->Population.Start, 100);
  Spec.Slots += Spec.PerHundred;
  CHECK_EQ(Spec.Slots, 75);
  CHECK_GT(Spec.Rings, 0);
  std::vector<std::string> Names;
  for (const JobSpec& Each : Spec.Jobs) Names.push_back(Each.Name);
  CHECK_EQ(Names, std::vector<std::string>{"guard", "toolmaker",
                                           "weaponsmith", "armourer", "hunter",
                                           "lumberjack", "miner", "gatherer"});
  const std::vector<SocialClass> Classes = {
      SocialClass::Garrison,  SocialClass::Skilled,   SocialClass::Skilled,
      SocialClass::Skilled,   SocialClass::Garrison,  SocialClass::Unskilled,
      SocialClass::Unskilled, SocialClass::Unskilled};
  for (std::size_t i = 0; i < Spec.Jobs.size(); ++i) {
    CHECK_EQ(Spec.Jobs[i].Class, Classes[i]);
  }
  CHECK_GT(Spec.Jobs[0].Security, 0);
  // the land's jobs each bring in their own goods
  const auto Good = [&Game](const char* Key) {
    const std::optional<std::size_t> Index =
        FindResource(Game->Resources(), Key);
    REQUIRE_MESSAGE(Index.has_value(), Key);
    return *Index;
  };
  CHECK_GT(Spec.Jobs[4].PerMinute[Good("meat")], 0);
  CHECK_GT(Spec.Jobs[5].PerMinute[Good("wood")], 0);
  CHECK_GT(Spec.Jobs[6].PerMinute[Good("iron")], 0);
  CHECK_GT(Spec.Jobs[7].PerMinute[Good("stone")], 0);

  // every land a city can stand on but ocean has all 75
  for (std::size_t b = 0; b < kBiomeCount; ++b) {
    if (b == static_cast<std::size_t>(BiomeType::Ocean)) continue;
    BiomeCounts All{};
    All[b] = 19;
    CHECK_MESSAGE(Sum(JobSlots(Spec, All)) == 75, b);
  }
  const std::vector<int32_t> Woods = JobSlots(Spec, Land(19, 0));
  const std::vector<int32_t> Peaks = JobSlots(Spec, Land(0, 19));
  CHECK_GT(Woods[5], Peaks[5]);
  CHECK_GT(Peaks[6], Woods[6]);
}

// ------------------------------------------------------------- filling

TEST_CASE("Jobs - each class fills its own jobs in priority order, the "
          "earlier first, and the rest stay idle") {
  CityJobsComponent City = StartingJobs(TestSpec(), Land(1, 1));
  REQUIRE_EQ(City.Slots, std::vector<int32_t>{4, 8, 8});
  CHECK_EQ(City.Filled, std::vector<int32_t>{0, 0, 0});

  FillJobs(&City, Heads(10, 2));
  CHECK_EQ(City.Filled, std::vector<int32_t>{2, 8, 2});
  FillJobs(&City, Heads(50, 50));
  CHECK_EQ(City.Filled, std::vector<int32_t>{4, 8, 8});
  // and empty again as people go
  FillJobs(&City, Heads(0, 0));
  CHECK_EQ(City.Filled, std::vector<int32_t>{0, 0, 0});
  FillJobs(&City, Heads(-7, -1));
  CHECK_EQ(City.Filled, std::vector<int32_t>{0, 0, 0});
}

TEST_CASE("Jobs - a city's security is what its filled guards keep") {
  CityJobsComponent City = StartingJobs(TestSpec(), Land(1, 1));
  FillJobs(&City, Heads(100, 3));
  CHECK_EQ(City.Security, 9);
  FillJobs(&City, Heads(100, 100));
  CHECK_EQ(City.Security, 12);
  FillJobs(&City, Heads(100, 0));
  CHECK_EQ(City.Security, 0);
}

TEST_CASE("Jobs - a job starts worked as its blueprint says, First jobs "
          "fill before the rest, and Off jobs not at all") {
  CityJobsComponent City = StartingJobs(TestSpec(), Land(1, 1));
  CHECK_EQ(City.Modes, std::vector<JobMode>(3, JobMode::Auto));
  CHECK_EQ(City.Order, std::vector<int32_t>{0, 1, 2});
  REQUIRE(SetJobMode(&City, "miner", JobMode::First));
  FillJobs(&City, Heads(10, 0));
  CHECK_EQ(City.Filled, std::vector<int32_t>{0, 2, 8});

  REQUIRE(SetJobMode(&City, "lumberjack", JobMode::Off));
  FillJobs(&City, Heads(20, 6));
  CHECK_EQ(City.Filled, std::vector<int32_t>{4, 0, 8});
  CHECK_EQ(City.Idle[kUnskilled], 12);
  CHECK_EQ(City.Idle[kGarrison], 2);
  // a class with no jobs is all idle
  ClassCounts Nobles = Heads(0, 0);
  Nobles[static_cast<std::size_t>(SocialClass::Noble)] = 5;
  FillJobs(&City, Nobles);
  CHECK_EQ(City.Idle, Nobles);

  JobsSpec Guarded = TestSpec();
  Guarded.Jobs[2].Mode = JobMode::Off;
  CHECK_EQ(StartingJobs(Guarded, Land(1, 1)).Modes[2], JobMode::Off);
}

TEST_CASE("Jobs - a job the city hasn't got, or a mode there is none of, "
          "changes nothing") {
  CityJobsComponent City = StartingJobs(TestSpec(), Land(1, 1));
  CHECK_FALSE(SetJobMode(&City, "priest", JobMode::First));
  CHECK_FALSE(SetJobMode(&City, "miner", JobMode::Count));
  CHECK_FALSE(SetJobMode(&City, "miner", static_cast<JobMode>(200)));
  CHECK_EQ(City.Modes, std::vector<JobMode>(3, JobMode::Auto));
}

TEST_CASE("Jobs - Auto jobs fill in order of what a worker's work is worth, "
          "what it makes less what it uses up, and in priority order on a "
          "tie") {
  CityJobsComponent City = StartingJobs(TestSpec(), Land(1, 1));
  // a lumberjack's wood is worth 100 x 10, a miner's iron 50 x 25
  RankJobs(&City, Rates({{kWood, 10}, {kIron, 25}}));
  CHECK_EQ(City.Order, std::vector<int32_t>{2, 1, 0});
  FillJobs(&City, Heads(10, 0));
  CHECK_EQ(City.Filled, std::vector<int32_t>{0, 2, 8});
  // a First job fills before them all, whatever it is worth
  REQUIRE(SetJobMode(&City, "lumberjack", JobMode::First));
  FillJobs(&City, Heads(10, 0));
  CHECK_EQ(City.Filled, std::vector<int32_t>{0, 8, 2});

  // nothing priced: all worth the same, in priority order
  RankJobs(&City, Rates());
  CHECK_EQ(City.Order, std::vector<int32_t>{0, 1, 2});
  RankJobs(&City, {});
  CHECK_EQ(City.Order, std::vector<int32_t>{0, 1, 2});

  // a miner's half an iron at 25 is worth 1250, a smith's 0.25 tools at 60
  // less its half an iron 250, and a lumberjack's wood at 3 is 300 - but at
  // 2 only 200
  JobsSpec Spec = TestSpec();
  JobSpec Smith = Job("smith", SocialClass::Unskilled);
  Smith.Fixed = 2;
  Smith.Inputs = Rates({{kIron, 50}});
  Smith.PerMinute = Rates({{kTools, 25}});
  Spec.Jobs.push_back(Smith);
  CityJobsComponent Smiths = StartingJobs(Spec, Land(1, 0));
  RankJobs(&Smiths, Rates({{kWood, 3}, {kIron, 25}, {kTools, 60}}));
  CHECK_EQ(Smiths.Order, std::vector<int32_t>{2, 1, 3, 0});
  RankJobs(&Smiths, Rates({{kWood, 2}, {kIron, 25}, {kTools, 60}}));
  CHECK_EQ(Smiths.Order, std::vector<int32_t>{2, 3, 1, 0});
}

TEST_CASE("Jobs - a city ranks its jobs by its market's prices every 30 "
          "seconds, and its workers follow") {
  entt::registry Registry;
  const entt::entity Town = City(&Registry, 10, 0, Land(1, 1));
  CityJobsComponent& Jobs = Registry.get<CityJobsComponent>(Town);
  std::fill(Jobs.Modes.begin(), Jobs.Modes.end(), JobMode::Auto);
  // ranked on the first tick, before anything is priced
  Work(&Registry, 1);
  CHECK_EQ(Jobs.Filled, std::vector<int32_t>{0, 8, 2});
  CHECK_EQ(Jobs.TicksToRank, 600);
  Work(&Registry, 599);
  CHECK_EQ(Jobs.Filled, std::vector<int32_t>{0, 8, 2});
  // wood and iron nobody wants are as cheap as they get, 2 and 6: a miner's
  // half an iron is worth more than a lumberjack's wood
  Work(&Registry, 1);
  CHECK_EQ(Jobs.Filled, std::vector<int32_t>{0, 2, 8});
  CHECK_EQ(Jobs.TicksToRank, 600);
}

// -------------------------------------------------------------- working

TEST_CASE("Jobs - a filled job brings in its goods a minute, in exactly a "
          "minute, and an empty one nothing") {
  entt::registry Registry;
  // 16 lumberjacks, one a wood a minute, and no miners
  const entt::entity Town = City(&Registry, 16, 4, Land(1, 0));
  Work(&Registry, kTicksPerMinute - 1);
  const ResourceCounts& Stock = Registry.get<CityStockComponent>(Town).Stock;
  CHECK_EQ(Stock[kWood], 15);
  Work(&Registry, 1);
  CHECK_EQ(Stock[kWood], 16);
  CHECK_EQ(Stock[kIron], 0);
  CHECK_EQ(Registry.get<CityJobsComponent>(Town).Security, 12);
}

TEST_CASE("Jobs - workers bring in goods only from the jobs they fill") {
  entt::registry Registry;
  // 8 lumberjacks and 2 of 8 miners at half an iron a minute each
  const entt::entity Town = City(&Registry, 10, 0, Land(1, 1));
  Work(&Registry, kTicksPerMinute * 3);
  const ResourceCounts& Stock = Registry.get<CityStockComponent>(Town).Stock;
  CHECK_EQ(Stock[kWood], 24);
  CHECK_EQ(Stock[kIron], 3);
  CHECK_EQ(Stock[kMeat], 0);
}

TEST_CASE("Jobs - a city with no people, or no jobs, brings in nothing") {
  entt::registry Registry;
  const entt::entity Empty = City(&Registry, 0, 0, Land(1, 1));
  const entt::entity Landless = City(&Registry, 100, 100, Land(0, 0));
  Work(&Registry, kTicksPerMinute * 2);
  CHECK_EQ(Registry.get<CityStockComponent>(Empty).Stock, Rates());
  CHECK_EQ(Registry.get<CityStockComponent>(Landless).Stock, Rates());
}

TEST_CASE("Jobs - a stock that can hold no more stays full") {
  entt::registry Registry;
  const entt::entity Town = City(&Registry, 100, 0, Land(1, 0));
  ResourceCounts& Stock = Registry.get<CityStockComponent>(Town).Stock;
  Stock[kWood] = std::numeric_limits<int32_t>::max() - 1;
  Work(&Registry, kTicksPerMinute);
  CHECK_EQ(Stock[kWood], std::numeric_limits<int32_t>::max());
}

TEST_CASE("Jobs - two simulations work alike, and the state hash sees "
          "every job filled and every tick of work") {
  entt::registry A;
  entt::registry B;
  City(&A, 40, 25, Land(4, 3));
  City(&B, 40, 25, Land(4, 3));
  const uint64_t Before = HashSimulation(A);
  CHECK_EQ(Before, HashSimulation(B));
  Work(&A, 1);
  CHECK_NE(HashSimulation(A), Before);
  Work(&A, 2999);
  Work(&B, 3000);
  CHECK_EQ(HashSimulation(A), HashSimulation(B));

  // filled but no further on
  const entt::entity Town = B.view<CityJobsComponent>().front();
  const uint64_t Worked = HashSimulation(B);
  B.get<CityJobsComponent>(Town).Filled[0] = 0;
  CHECK_NE(HashSimulation(B), Worked);
  const uint64_t Unfilled = HashSimulation(B);
  SetJobMode(&B.get<CityJobsComponent>(Town), "guard", JobMode::Off);
  CHECK_NE(HashSimulation(B), Unfilled);
}

// ------------------------------------------------------------ blueprints

TEST_CASE("Jobs - a city founded on the globe shares its jobs by the land "
          "round where it stands") {
  const Globe& World = TestGlobe();
  TownWorld Towns(&World);
  const Vec3 At = World.GetTile(0).GetCenter() * World.GetRadius();
  const entt::entity Town = Towns.Found(At);
  CHECK_EQ(Towns.Jobs(Town).Slots,
           JobSlots(TestSpec(), LandAround(World, 0, 1)));
  CHECK_EQ(Towns.Jobs(Town).Jobs, TestSpec().Jobs);
}

TEST_CASE("Jobs - a city founded with no globe has only its fixed jobs") {
  TownWorld Towns;
  const entt::entity Town = Towns.Found(Vec3(0.f, 1.f, 0.f));
  CHECK_EQ(Towns.Jobs(Town).Slots, std::vector<int32_t>{4, 0, 0});
}

TEST_CASE("Jobs - a blueprint's jobs are read in order, goods to the "
          "hundredth, and a blueprint without them has none") {
  std::string Why;
  const std::optional<EntityCatalogue> Catalogue =
      CatalogueWith(TestJobs(), &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  const JobsSpec& Spec = Catalogue->Find("town")->Jobs;
  CHECK_EQ(Spec.Slots, 20);
  CHECK_EQ(Spec.Rings, 1);
  CHECK_EQ(Spec.Jobs, TestSpec().Jobs);
  const std::optional<EntityCatalogue> Off = CatalogueWith(
      R"(, "jobs": { "slots": 2, "rings": 0, "list": [ { "name": "g",
      "label": "G", "class": "garrison", "fixed": 1, "mode": "off" },
      { "name": "h", "label": "H", "class": "garrison", "fixed": 1,
      "mode": "first" } ] })",
      &Why);
  REQUIRE_MESSAGE(Off.has_value(), Why);
  CHECK_EQ(Off->Find("town")->Jobs.Jobs[0].Mode, JobMode::Off);
  CHECK_EQ(Off->Find("town")->Jobs.Jobs[1].Mode, JobMode::First);

  const std::optional<EntityCatalogue> Bare = CatalogueWith("", &Why);
  REQUIRE_MESSAGE(Bare.has_value(), Why);
  CHECK_EQ(Bare->Find("town")->Jobs.Slots, 0);
  CHECK(Bare->Find("town")->Jobs.Jobs.empty());
}

TEST_CASE("Jobs - a blueprint's jobs are refused when they can't be used") {
  const std::string Fine =
      R"({ "name": "g", "label": "G", "class": "garrison", "fixed": 1 })";
  CHECK(Says(Refusal(R"(, "jobs": 3)"), "not an object"));
  CHECK(Says(Refusal(R"(, "jobs": { "rings": 1, "list": [] })"), "slots"));
  CHECK(Says(Refusal(R"(, "jobs": { "slots": -1, "rings": 1, "list": [] })"),
             "fewer than no"));
  CHECK(Says(Refusal(R"(, "jobs": { "slots": 5, "rings": 9, "list": [] })"),
             "\"rings\" is not 0 to 8"));
  CHECK(Says(Refusal(R"(, "jobs": { "slots": 5, "rings": 1 })"), "\"list\""));
  CHECK(Says(Refusal(WithGuard("4")), "not an object"));
  CHECK(Says(Refusal(WithGuard(R"({ "label": "G", "class": "garrison",
      "fixed": 1 })")),
             "name"));
  CHECK(Says(Refusal(WithGuard(R"({ "name": "", "label": "G",
      "class": "garrison", "fixed": 1 })")),
             "empty name"));
  CHECK(Says(Refusal(WithGuard(R"({ "name": "g", "label": "G",
      "class": "serf", "fixed": 1 })")),
             "serf"));
  CHECK(Says(Refusal(WithGuard(R"({ "name": "g", "label": "G",
      "class": "garrison" })")),
             "either"));
  CHECK(Says(Refusal(WithGuard(R"({ "name": "g", "label": "G",
      "class": "garrison", "fixed": 1, "weights": {} })")),
             "either"));
  CHECK(Says(Refusal(WithGuard(R"({ "name": "g", "label": "G",
      "class": "garrison", "fixed": 0 })")),
             "above zero"));
  CHECK(Says(Refusal(WithGuard(R"({ "name": "g", "label": "G",
      "class": "garrison", "fixed": 21 })")),
             "more than"));
  CHECK(Says(Refusal(WithGuard(R"({ "name": "g", "label": "G",
      "class": "garrison", "weights": { "Swamp": 1 } })")),
             "Swamp"));
  CHECK(Says(Refusal(WithGuard(R"({ "name": "g", "label": "G",
      "class": "garrison", "weights": { "Forest": -1 } })")),
             "out of range"));
  CHECK(Says(Refusal(WithGuard(R"({ "name": "g", "label": "G",
      "class": "garrison", "weights": { "Forest": "lots" } })")),
             "wrong type"));
  CHECK(Says(Refusal(WithGuard(R"({ "name": "g", "label": "G",
      "class": "garrison", "fixed": 1, "per_minute": { "gold": 1 } })")),
             "gold"));
  CHECK(Says(Refusal(WithGuard(R"({ "name": "g", "label": "G",
      "class": "garrison", "fixed": 1, "per_minute": { "wood": 101 } })")),
             "out of range"));
  CHECK(Says(Refusal(WithGuard(R"({ "name": "g", "label": "G",
      "class": "garrison", "fixed": 1, "security": -1 })")),
             "security"));
  CHECK(Says(Refusal(WithGuard(R"({ "name": "g", "label": "G",
      "class": "garrison", "fixed": 1, "mode": "sometimes" })")),
             "sometimes"));
  CHECK(Says(Refusal(WithGuard(R"({ "name": "g", "label": "G",
      "class": "garrison", "fixed": 1, "mode": 2 })")),
             "wrong type"));
  CHECK(Says(Refusal(WithGuard(Fine + ", " + Fine)), "two called"));
  CHECK(Says(Refusal(TestJobs(), "unit"), "only a city has jobs"));
}

TEST_CASE("Jobs - a city's jobs go over the wire with its command") {
  SpawnCityCommand City("n", "", "e", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
                        {BiomeType::Plains}, 30, 2);
  City.Jobs = TestSpec();
  std::vector<uint8_t> Wire;
  CommandCodec::Encode(QueuedCommand{1, 2, 0, City}, &Wire);
  size_t Offset = 0;
  const std::optional<QueuedCommand> Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  const JobsSpec& Spec = std::get<SpawnCityCommand>(Got->Command).Jobs;
  CHECK_EQ(Spec.Slots, 20);
  CHECK_EQ(Spec.Rings, 1);
  CHECK_EQ(Spec.Jobs, TestSpec().Jobs);

  // jobs cut off on the wire are no command at all
  Wire.resize(Wire.size() / 2);
  Offset = 0;
  CHECK_FALSE(CommandCodec::Decode(Wire, &Offset).has_value());
}

// ------------------------------------------------- reporting to the player

TEST_CASE("Jobs - the player is sent their selected city's jobs and "
          "security, again only once they change, and nothing with no city "
          "selected") {
  TownWorld Towns;
  const entt::entity Town = Towns.Found(Vec3(0.f, 1.f, 0.f));
  Towns.Factory.SendCityJobs();
  CHECK(Towns.Inbox.TakeJobs().empty());

  Towns.Select(Town);
  Towns.Factory.SendCityJobs();
  std::vector<CityJobsEvent> Sent = Towns.Inbox.TakeJobs();
  REQUIRE_EQ(Sent.size(), 1);
  CHECK_EQ(Sent[0],
           CityJobsEvent({{"guard", "guard", 4, JobMode::Auto, 0},
                          {"lumberjack", "lumberjack", 0, JobMode::Auto, 0},
                          {"miner", "miner", 0, JobMode::Auto, 0}},
                         ClassCounts{}, 0));
  Towns.Factory.SendCityJobs();
  CHECK(Towns.Inbox.TakeJobs().empty());

  FillJobs(&Towns.Jobs(Town), Heads(3, 2));
  Towns.Factory.SendCityJobs();
  Sent = Towns.Inbox.TakeJobs();
  REQUIRE_EQ(Sent.size(), 1);
  CHECK_EQ(Sent[0].Jobs[0].Filled, 2);
  CHECK_EQ(Sent[0].Idle[kUnskilled], 3);
  CHECK_EQ(Sent[0].Security, 6);

  Towns.Factory.Apply(ClearSelectionCommand(1));
  Towns.Inbox.TakeSelectionResults();
  FillJobs(&Towns.Jobs(Town), Heads(0, 3));
  Towns.Factory.SendCityJobs();
  CHECK(Towns.Inbox.TakeJobs().empty());
}

TEST_CASE("Jobs - a player sets how their selected city's job is worked, "
          "and of no city they don't own or haven't selected") {
  TownWorld Towns;
  const entt::entity Town = Towns.Found(Vec3(0.f, 1.f, 0.f));
  // not selected yet
  Towns.Factory.Apply(SetJobModeCommand(1, "guard", JobMode::Off));
  CHECK_EQ(Towns.Jobs(Town).Modes[0], JobMode::Auto);

  Towns.Select(Town);
  Towns.Factory.Apply(SetJobModeCommand(1, "guard", JobMode::Off));
  CHECK_EQ(Towns.Jobs(Town).Modes[0], JobMode::Off);
  Towns.Factory.Apply(SetJobModeCommand(1, "priest", JobMode::First));
  Towns.Factory.Apply(SetJobModeCommand(1, "miner", JobMode::Count));
  CHECK_EQ(Towns.Jobs(Town).Modes,
           std::vector<JobMode>{JobMode::Off, JobMode::Auto, JobMode::Auto});
  // another player's town isn't theirs to change, selected or not
  Towns.Registry.get<OwnershipComponent>(Town).PlayerID = 2;
  Towns.Factory.Apply(SetJobModeCommand(1, "guard", JobMode::First));
  CHECK_EQ(Towns.Jobs(Town).Modes[0], JobMode::Off);
}

// -------------------------------------------------------------- window

TEST_CASE("City management tab - a JOBS button sits under PROJECTS, inside "
          "the actions box, and shows with the tab") {
  JobsWorld World;
  CHECK_FALSE(World.Find("city_tab_jobs").Visible);

  World.Tab.ShowFor(std::string("Sargot"));
  const UiElement Actions = World.Find("city_tab_actions");
  const UiElement Projects = World.Find("city_tab_projects");
  const UiElement Market = World.Find("city_tab_market");
  const UiElement Jobs = World.Find("city_tab_jobs");
  CHECK(Jobs.Visible);
  CHECK(Jobs.Left == doctest::Approx(Projects.Left));
  CHECK_GE(Jobs.Top, Projects.Top + Projects.Height);
  CHECK_GE(Jobs.Top, Market.Top + Market.Height);
  CHECK_GT(Projects.Top, Actions.Top);
  CHECK_LT(Jobs.Top + Jobs.Height, Actions.Top + Actions.Height);
  REQUIRE_FALSE(Jobs.Children.empty());
  CHECK_EQ(Overlays().GetModel().Find(Jobs.Children[0])->Caption, "JOBS");

  World.Tab.ShowFor(std::nullopt);
  CHECK_FALSE(World.Find("city_tab_jobs").Visible);
}

TEST_CASE("City management tab - JOBS opens a window in the middle of the "
          "screen with the city's security, its jobs and each kind of job, "
          "and its X closes it") {
  JobsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Tab.ShowJobs(Report(20));
  CHECK_FALSE(World.Tab.JobsOpen());
  CHECK_FALSE(World.Find("city_jobs_window").Visible);
  CHECK_FALSE(World.Find("city_jobs_0").Visible);

  World.Press("city_tab_jobs");
  CHECK(World.Tab.JobsOpen());
  const UiElement Window = World.Find("city_jobs_window");
  const UiElement Box = World.Find("city_jobs_box");
  CHECK(Window.Visible);
  CHECK(Window.Left + Window.Width * 0.5f == doctest::Approx(0.5f));
  CHECK(Window.Top + Window.Height * 0.5f == doctest::Approx(0.5f));
  CHECK(Box.Visible);
  CHECK(Box.Bordered);
  CHECK_LT(World.Find("city_jobs_close").Top +
               World.Find("city_jobs_close").Height,
           Box.Top);

  const std::vector<std::pair<std::string, std::string>> Expected = {
      {"Jobs", "22 / 75"},     {"Guard", "10 / 10"},
      {"Hunter", "12 / 15"},   {"Miner", "0 / 50"},
      {"UNEMPLOYED", "32"},    {"Unskilled", "25"},
      {"Skilled", "0"},        {"Nobles", "7"},
      {"Wealthy", "0"},        {"Garrison", "0"}};
  float Above = 0.f;
  for (std::size_t i = 0; i < Expected.size(); ++i) {
    const std::string Name = "city_jobs_" + std::to_string(i);
    const UiElement Label = World.Find(Name + "_label");
    const UiElement Value = World.Find(Name);
    CHECK(Label.Visible);
    CHECK(Value.Visible);
    CHECK_EQ(Label.Caption, Expected[i].first);
    CHECK_EQ(Value.Caption, Expected[i].second);
    CHECK_EQ(Label.Parent, Box.Name);
    CHECK_GE(Label.Top, Above);
    CHECK(Value.Top == doctest::Approx(Label.Top));
    CHECK_LE(Label.Left + Label.Width, Value.Left);
    CHECK_LE(Value.Top + Value.Height, Box.Height);
    Above = Label.Top + Label.Height;
  }

  World.Press("city_jobs_close");
  CHECK_FALSE(World.Tab.JobsOpen());
  CHECK_FALSE(World.Find("city_jobs_window").Visible);
  CHECK_FALSE(World.Find("city_jobs_0").Visible);
  CHECK(World.Tab.IsOpen());
}

TEST_CASE("City management tab - the jobs window keeps up while closed, and "
          "lines for jobs a city no longer has are hidden") {
  JobsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Tab.ShowJobs(Report(20));
  World.Press("city_tab_jobs");
  World.Tab.ShowJobs(
      CityJobsEvent({{"guard", "Guard", 10, JobMode::First, 4}}, ClassCounts{},
                    8));
  CHECK_EQ(World.Find("city_jobs_0").Caption, "4 / 10");
  CHECK_EQ(World.Find("city_jobs_2_label").Caption, "UNEMPLOYED");
  CHECK(World.Find("city_jobs_7").Visible);
  CHECK_FALSE(World.Find("city_jobs_8").Visible);
  CHECK_FALSE(World.Find("city_jobs_9_label").Visible);
  CHECK(World.Find("city_jobs_mode_0").Visible);
  CHECK_FALSE(World.Find("city_jobs_mode_1").Visible);
  CHECK_FALSE(World.Find("city_jobs_mode_2").Visible);

  World.Press("city_jobs_close");
  World.Tab.ShowJobs(Report(1));
  CHECK_EQ(World.Find("city_jobs_0").Caption, "22 / 75");
  CHECK_FALSE(World.Find("city_jobs_9").Visible);
  CHECK_FALSE(World.Find("city_jobs_mode_2").Visible);
  World.Press("city_tab_jobs");
  CHECK(World.Find("city_jobs_9").Visible);
  CHECK(World.Find("city_jobs_mode_2").Visible);
}

TEST_CASE("City management tab - each job's mode button sits beside its "
          "number, says how it is worked, and sets the next mode, only "
          "while the window is open") {
  JobsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Tab.ShowJobs(Report(0));
  World.Press("city_tab_jobs");
  const char* Captions[] = {"FIRST", "AUTO", "OFF"};
  for (std::size_t j = 0; j < 3; ++j) {
    const UiElement Button =
        World.Find("city_jobs_mode_" + std::to_string(j));
    const UiElement Value = World.Find("city_jobs_" + std::to_string(j + 1));
    const UiElement Box = World.Find("city_jobs_box");
    const float ValueLeft = Box.Left + Value.Left;
    const float ValueTop = Box.Top + Value.Top;
    CHECK(Button.Visible);
    CHECK_GE(Button.Left, ValueLeft + Value.Width);
    CHECK_LT(Button.Left + Button.Width, Box.Left + Box.Width);
    // on the value's line
    CHECK_LT(Button.Top, ValueTop + Value.Height);
    CHECK_GT(Button.Top + Button.Height, ValueTop);
    REQUIRE_FALSE(Button.Children.empty());
    CHECK_EQ(Overlays().GetModel().Find(Button.Children[0])->Caption,
             Captions[j]);
  }
  // each the next round: FIRST to OFF, AUTO to FIRST, OFF back to AUTO
  World.Press("city_jobs_mode_0");
  World.Press("city_jobs_mode_1");
  World.Press("city_jobs_mode_2");
  CHECK_EQ(World.Set, std::vector<std::pair<std::string, JobMode>>{
                          {"guard", JobMode::Off},
                          {"hunter", JobMode::First},
                          {"miner", JobMode::Auto}});

  // a press already on its way once the window closed sets nothing
  World.Press("city_jobs_close");
  World.Inbox.Enqueue(JobModePressedCommand{0});
  World.Inbox.Dispatch();
  // nor one past the city's jobs
  World.Press("city_tab_jobs");
  World.Inbox.Enqueue(JobModePressedCommand{3});
  World.Inbox.Dispatch();
  CHECK_EQ(World.Set.size(), 3);
}

TEST_CASE("City management tab - security is the last line of the city's "
          "population box, kept up to date") {
  JobsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  const UiElement Security = World.Find("city_tab_population_security");
  const UiElement Label = World.Find("city_tab_population_security_label");
  const UiElement Garrison = World.Find("city_tab_population_garrison");
  const UiElement Box = World.Find("city_tab_population");
  CHECK(Security.Visible);
  CHECK_EQ(Label.Caption, "Security");
  CHECK_EQ(Security.Parent, Box.Name);
  CHECK_GT(Security.Top, Garrison.Top);
  CHECK_LE(Security.Top + Security.Height, Box.Height);
  CHECK_LT(Box.Top + Box.Height, World.Find("city_tab_actions").Top);
  World.Tab.ShowJobs(Report(20));
  CHECK_EQ(World.Find("city_tab_population_security").Caption, "20");
  World.Tab.ShowJobs(Report(6));
  CHECK_EQ(World.Find("city_tab_population_security").Caption, "6");
}

TEST_CASE("City management tab - the jobs, market and projects windows are "
          "never open together, and close with the tab") {
  JobsWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Press("city_tab_jobs");
  REQUIRE(World.Tab.JobsOpen());
  World.Press("city_tab_market");
  CHECK(World.Tab.MarketOpen());
  CHECK_FALSE(World.Tab.JobsOpen());
  World.Press("city_tab_jobs");
  CHECK(World.Tab.JobsOpen());
  CHECK_FALSE(World.Tab.MarketOpen());
  World.Press("city_tab_projects");
  CHECK(World.Tab.ProjectsOpen());
  CHECK_FALSE(World.Tab.JobsOpen());
  CHECK_FALSE(World.Find("city_jobs_box").Visible);

  World.Press("city_tab_jobs");
  World.Tab.ShowFor(std::nullopt);
  CHECK_FALSE(World.Tab.JobsOpen());
  CHECK_FALSE(World.Find("city_jobs_window").Visible);
  // a press already on its way when the tab closed opens nothing
  World.Inbox.Enqueue(OpenCityJobsCommand{});
  World.Inbox.Dispatch();
  CHECK_FALSE(World.Tab.JobsOpen());
}
