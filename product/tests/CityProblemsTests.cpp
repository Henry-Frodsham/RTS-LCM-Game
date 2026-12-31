// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "TestThreadIds.h"
#include "DetachedRenderQueue.h"
#include "TestPlayerInbox.h"
#include "TestResources.h"
#include "engine/core/ErrorReporter.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "net/CommandCodec.h"
#include "engine/render/RenderSystem.h"
#include "sim/CityHousing.h"
#include "sim/CityBuildings.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/ECSHelper.h"
#include "sim/EntityBlueprints.h"
#include "sim/TransformComponent.h"
#include "sim/Treasury.h"
#include "sim/WorldEvent.h"
#include "ui/CityManagementTab.h"
#include "engine/ui/OverlayController.h"

// showing problems, not tables: what holds each job and class back, a
// city's worst problems on its tab, the market's net in red and green, and
// storage limits that cap a city's hoard

namespace {
constexpr auto kPeasants = static_cast<std::size_t>(SocialClass::Peasants);
constexpr auto kSkilled = static_cast<std::size_t>(SocialClass::Skilled);
constexpr int32_t kOwner = 7;

BuildingSpec Building(const char* Name, SocialClass Class) {
  BuildingSpec Spec;
  Spec.Name = Spec.Label = Name;
  Spec.Staff[static_cast<std::size_t>(Class)] = 1;
  Spec.Levels = 2;
  Spec.PerMinute = Spec.Inputs = Spec.Upkeep = Rates();
  return Spec;
}

// a lumberjack's and a smith's jobs, with nobody in them yet
CityBuildingsComponent TwoBuildings() {
  BuildingsSpec Spec;
  Spec.Buildings = {Building("lumberjack", SocialClass::Peasants),
               Building("smith", SocialClass::Skilled)};
  return StartingBuildings(Spec, {});
}

// a placed city holding Storage of each good, owned by kOwner unless Owned
// is false, with Stone in stock and Wanting heads each wanting a stone a
// minute
entt::entity StoreCity(entt::registry* Registry, int32_t Storage,
                       int32_t Stone, int32_t Wanting, bool Owned = true) {
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Vec3::UnitY(), Vec3::UnitY());
  if (Owned) Registry->emplace<OwnershipComponent>(Entity, kOwner);
  CityPopulationComponent People;
  People.Heads[kPeasants] = Wanting;
  People.Savings.fill(kRich);
  People.Needs[kPeasants] = Basic(Rates({{kStone, 100}}));
  Registry->emplace<CityPopulationComponent>(Entity, People);
  CityStockComponent Stock = StartingStock(TestGoods(), Storage);
  Stock.Stock[kStone] = Stone;
  Registry->emplace<CityStockComponent>(Entity, Stock);
  Registry->emplace<CityBuildingsComponent>(Entity, StartingBuildings({}, {}));
  return Entity;
}

int32_t StoneIn(const entt::registry& Registry, entt::entity City) {
  return Registry.get<CityStockComponent>(City).Stock[kStone];
}

// a catalogue with TestGoods and a town of 10 peasants, housing no more,
// each eating meat, with Extra (JSON) after its population, or the reason
// it was refused
std::optional<EntityCatalogue> CatalogueWith(const std::string& Extra,
                                             std::string* Why) {
  return EntityCatalogue::Parse(
      R"({ "destroy_label": "DES", )" + TestGoodsJson() + R"(
    "found_without_selection": [ "town" ],
    "blueprints": [ { "name": "town", "label": "TOWN", "archetype": "city",
      "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
      "units_per_minute": 0, "population": { "start": 10, "capacity": 10,
      "seconds_per_person": 10, "mix": { "peasants": 100 },
      "needs": { "peasants": { "basic": { "meat": 0.06 } } } } )" +
          Extra + " } ] }",
      Why);
}

bool RefusedSaying(const std::string& Extra, const char* Part) {
  std::string Why;
  if (CatalogueWith(Extra, &Why).has_value()) return false;
  const bool Found = Why.find(Part) != std::string::npos;
  if (!Found) MESSAGE(Why);
  return Found;
}

OverlayController& Overlays() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  return *RS.GetOverlayController();
}

int NextThreadNumber() {
  return NextTestThread();
}

const UiElement& Find(const std::string& Name, int Thread) {
  const UiElement* Found =
      Overlays().GetModel().Find(Name + "_" + std::to_string(Thread));
  REQUIRE(Found != nullptr);
  return *Found;
}
}  // namespace

// ------------------------------------------------------- what holds back

TEST_CASE("Problems - a job records how much of its work it did and the "
          "good that held it back, a missing input before worn upkeep") {
  entt::registry Registry;
  const entt::entity Town = Registry.create();
  Registry.emplace<TransformComponent>(Town, Vec3::UnitY(), Vec3::UnitY());
  CityPopulationComponent People;
  People.Heads[kPeasants] = 1;
  People.Savings.fill(kRich);
  People.Needs[kPeasants] = Basic(Rates({{kMeat, 6}}));
  Registry.emplace<CityPopulationComponent>(Town, People);
  Registry.emplace<CityStockComponent>(Town, StartingStock(TestGoods()));
  // makes wood from iron, wearing tools, at half pace without them
  BuildingsSpec Spec;
  Spec.WithoutUpkeep = 50;
  BuildingSpec Smelter = Building("smelter", SocialClass::Peasants);
  Smelter.Levels = 1;
  Smelter.Inputs = Rates({{kIron, 100}});
  Smelter.Upkeep = Rates({{kTools, 10}});
  Smelter.PerMinute = Rates({{kWood, 100}});
  Spec.Buildings = {Smelter};
  Registry.emplace<CityBuildingsComponent>(Town, StartingBuildings(Spec, {}));

  WorkBuildings(&Registry);
  const CityBuildingsComponent& Buildings =
      Registry.get<CityBuildingsComponent>(Town);
  CHECK_EQ(Buildings.Output, std::vector<int32_t>{0});
  CHECK_EQ(Buildings.ShortOf, std::vector<int32_t>{kIron});
  // and its one head, with no meat
  const auto& Fed = Registry.get<CityPopulationComponent>(Town);
  CHECK_EQ(Fed.Met[kPeasants], 0);
  CHECK_EQ(Fed.Lacking[kPeasants], kMeat);
  CHECK_EQ(Fed.Lacking[kSkilled], kNoGood);

  Registry.get<CityStockComponent>(Town).Stock[kIron] = 10;
  WorkBuildings(&Registry);
  CHECK_EQ(Buildings.Output, std::vector<int32_t>{5000});
  CHECK_EQ(Buildings.ShortOf, std::vector<int32_t>{kTools});

  Registry.get<CityStockComponent>(Town).Stock[kTools] = 10;
  WorkBuildings(&Registry);
  CHECK_EQ(Buildings.Output, std::vector<int32_t>{kWholeShare});
  CHECK_EQ(Buildings.ShortOf, std::vector<int32_t>{kNoGood});
}

TEST_CASE("Problems - a city's worst three, each kind in order and the "
          "worst of a kind first, and none for a city with no trouble") {
  CityBuildingsComponent Buildings = TwoBuildings();
  Buildings.Filled = {2, 2};
  Buildings.Output = {5000, kWholeShare};
  Buildings.ShortOf = {kTools, kNoGood};
  Buildings.Idle[kPeasants] = 6;
  Buildings.Idle[kSkilled] = 3;
  CityPopulationComponent People;
  People.Heads[kPeasants] = 8;
  People.Heads[kSkilled] = 5;
  People.Capacity = 13;
  People.Met[kPeasants] = 6000;
  People.Met[kSkilled] = 3000;
  People.Lacking[kPeasants] = kMeat;
  People.Lacking[kSkilled] = kTools;
  CityStockComponent Stock = StartingStock(TestGoods(), 10);
  Stock.Stock[kWood] = 10;

  using P = CityProblem;
  using K = ProblemKind;
  CHECK_EQ(FindProblems(Buildings, People, Stock),
           std::vector<P>{{K::Short, 1, kTools, 30, true},
                          {K::Short, 0, kMeat, 60, true},
                          {K::StoreFull, -1, kWood, 10}});
  People.Met = AllMet();
  CHECK_EQ(FindProblems(Buildings, People, Stock),
           std::vector<P>{{K::Slowed, 0, kTools, 50, true},
                          {K::StoreFull, -1, kWood, 10},
                          {K::HousingFull}});
  Buildings.Output = {kWholeShare, kWholeShare};
  Stock.Stock[kWood] = 9;
  CHECK_EQ(FindProblems(Buildings, People, Stock),
           std::vector<P>{{K::HousingFull}, {K::Idle, 0, kNoGood, 6}});
  // a class with no jobs isn't out of work, and nor is anyone in an empty
  // job slowed
  People.Capacity = kNoCapacity;
  Buildings.Idle = {};
  Buildings.Idle[static_cast<std::size_t>(SocialClass::Noble)] = 4;
  Buildings.Filled = {0, 0};
  Buildings.Output = {0, 0};
  CHECK(FindProblems(Buildings, People, Stock).empty());
}

TEST_CASE("Problems - a good short for several classes and buildings is "
          "one problem, the worst of them, and so are the unemployed") {
  CityBuildingsComponent Buildings = TwoBuildings();
  Buildings.Filled = {2, 2};
  Buildings.Output = {2000, 4000};
  Buildings.ShortOf = {kMeat, kMeat};
  Buildings.Idle[kPeasants] = 2;
  Buildings.Idle[kSkilled] = 5;
  CityPopulationComponent People;
  People.Heads[kPeasants] = 8;
  People.Heads[kSkilled] = 5;
  People.Met[kPeasants] = 3000;
  People.Met[kSkilled] = 1000;
  People.Lacking[kPeasants] = kMeat;
  People.Lacking[kSkilled] = kMeat;
  const CityStockComponent Stock = StartingStock(TestGoods());

  using P = CityProblem;
  using K = ProblemKind;
  CHECK_EQ(FindProblems(Buildings, People, Stock),
           std::vector<P>{{K::Short, 1, kMeat, 10, true},
                          {K::Idle, 1, kNoGood, 5}});
}

TEST_CASE("Problems - a shortage with a caravan bringing the good is "
          "marked so, and ranks after those of its kind with none coming") {
  CityBuildingsComponent Buildings = TwoBuildings();
  Buildings.Filled = {2, 0};
  Buildings.Output = {5000, kWholeShare};
  Buildings.ShortOf = {kTools, kNoGood};
  constexpr auto kSkilled = static_cast<std::size_t>(SocialClass::Skilled);
  CityPopulationComponent People;
  People.Heads[kPeasants] = 8;
  People.Met[kPeasants] = 2000;
  People.Lacking[kPeasants] = kMeat;
  People.Heads[kSkilled] = 3;
  People.Met[kSkilled] = 6000;
  People.Lacking[kSkilled] = kIron;
  CityStockComponent Stock = StartingStock(TestGoods());
  Stock.Inbound[kMeat] = 5;

  using P = CityProblem;
  using K = ProblemKind;
  const int32_t Skilled = static_cast<int32_t>(kSkilled);
  // the peasants are worse off, but their meat is on its way
  CHECK_EQ(FindProblems(Buildings, People, Stock),
           std::vector<P>{{K::Short, Skilled, kIron, 60, true},
                          {K::Short, 0, kMeat, 20, false},
                          {K::Slowed, 0, kTools, 50, true}});
  Stock.Inbound[kIron] = 1;
  Stock.Inbound[kTools] = 1;
  CHECK_EQ(FindProblems(Buildings, People, Stock),
           std::vector<P>{{K::Short, 0, kMeat, 20, false},
                          {K::Short, Skilled, kIron, 60, false},
                          {K::Slowed, 0, kTools, 50, false}});
  // a market too short to count the good has nothing coming
  Stock.Inbound.clear();
  for (const CityProblem& Problem : FindProblems(Buildings, People, Stock)) {
    CHECK(Problem.NoneComing);
  }
}

TEST_CASE("Problems - the player is sent their tab city's problems with "
          "their goods and classes by label") {
  std::string Why;
  const std::optional<EntityCatalogue> Catalogue = CatalogueWith("", &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory{&Registry, &Reporter, NoRenderer.Links()};
  TestPlayerInbox Inbox;
  Factory.SetCatalogue(*Catalogue);
  Inbox.RegisterWith(&Factory, 1);
  const entt::entity Town = Factory.SpawnFromBlueprint(SpawnBlueprintCommand(
      "town", "n", "e", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(), BiomeType::Plains,
      1));
  const bool Placed = Town != entt::null;
  REQUIRE(Placed);
  NoRenderer.Queue.Dispatch();
  Factory.Apply(SelectAtCursorCommand(
      1, SimRay(Vec3(0.f, 2.f, 0.f), -Vec3::UnitY()), false));
  Inbox.TakeSelectionResults();

  WorkBuildings(&Registry);
  Factory.SendCityBuildings();
  const std::vector<CityBuildingsEvent> Sent = Inbox.TakeBuildings();
  REQUIRE_EQ(Sent.size(), 1u);
  CHECK_EQ(Sent[0].Problems,
           std::vector<ProblemReport>{
               {ProblemKind::Short, "Peasants", "Meat", 0, true},
               {ProblemKind::HousingFull, "", "", 0}});
}

// --------------------------------------------------------------- the tab

TEST_CASE("City management tab - the tab's last box lists the city's "
          "problems a line each, or says there are none") {
  const int Thread = NextThreadNumber();
  EventBus Bus;
  EventQueue Inbox{&Bus};
  CityManagementTab Tab{Thread};
  Tab.Listen(Bus, &Inbox, nullptr);
  Tab.ShowFor(std::string("Sargot"));
  CHECK(Find("city_tab_problems", Thread).Visible);
  CHECK_EQ(Find("city_tab_problem_0", Thread).Caption, "No problems");

  CityBuildingsEvent Buildings({}, ClassCounts{}, 0);
  // by cause alone, naming neither the class nor the building
  Buildings.Problems = {{ProblemKind::Short, "Peasants", "Meat", 60},
                   {ProblemKind::Slowed, "Armourer", "Iron", 40},
                   {ProblemKind::StoreFull, "", "Wood", 200}};
  Tab.ShowBuildings(Buildings);
  CHECK_EQ(Find("city_tab_problem_0", Thread).Caption, "Meat shortage");
  CHECK_EQ(Find("city_tab_problem_1", Thread).Caption, "Iron shortage");
  CHECK_EQ(Find("city_tab_problem_2", Thread).Caption, "Wood surplus");

  Buildings.Problems = {{ProblemKind::HousingFull, "", "", 0},
                   {ProblemKind::Idle, "Skilled", "", 12}};
  Tab.ShowBuildings(Buildings);
  CHECK_EQ(Find("city_tab_problem_0", Thread).Caption, "Housing full");
  CHECK_EQ(Find("city_tab_problem_1", Thread).Caption, "High unemployment");
  CHECK_EQ(Find("city_tab_problem_2", Thread).Caption, "");

  Tab.ShowBuildings(CityBuildingsEvent({}, ClassCounts{}, 0));
  CHECK_EQ(Find("city_tab_problem_0", Thread).Caption, "No problems");
  CHECK_EQ(Find("city_tab_problem_1", Thread).Caption, "");

  // under the actions box, and inside the tab
  const UiElement& Problems = Find("city_tab_problems", Thread);
  const UiElement& Actions = Find("city_tab_actions", Thread);
  const UiElement& Panel = Find("city_tab_panel", Thread);
  CHECK_GE(Problems.Top, Actions.Top + Actions.Height);
  CHECK_LE(Problems.Top + Problems.Height, Panel.Top + Panel.Height);
  Tab.ShowFor(std::nullopt);
  CHECK_FALSE(Find("city_tab_problems", Thread).Visible);
}

TEST_CASE("City management tab - a village's problems name it, and the "
          "tab says what a settlement is bound to or has bound to it") {
  const int Thread = NextThreadNumber();
  EventBus Bus;
  EventQueue Inbox{&Bus};
  CityManagementTab Tab{Thread};
  Tab.Listen(Bus, &Inbox, nullptr);
  Tab.ShowFor(std::string("Sargot"));
  CHECK_EQ(Find("city_tab_population_bound_label", Thread).Caption, "");
  CHECK_EQ(Find("city_tab_population_bound", Thread).Caption, "");

  CityBuildingsEvent City({}, ClassCounts{}, 0);
  City.Problems = {{ProblemKind::VillageShort, "Sargot Camp", "Bread", 40},
                   {ProblemKind::VillageFull, "Sargot Mine", "", 20}};
  City.Villages = 2;
  City.MaxVillages = 3;
  Tab.ShowBuildings(City);
  CHECK_EQ(Find("city_tab_problem_0", Thread).Caption,
           "Sargot Camp short of Bread");
  CHECK_EQ(Find("city_tab_problem_1", Thread).Caption, "Sargot Mine full");
  CHECK_EQ(Find("city_tab_population_bound_label", Thread).Caption,
           "Villages");
  CHECK_EQ(Find("city_tab_population_bound", Thread).Caption, "2 / 3");

  CityBuildingsEvent Village({}, ClassCounts{}, 0);
  Village.Parent = "Sargot";
  Tab.ShowBuildings(Village);
  CHECK_EQ(Find("city_tab_population_bound_label", Thread).Caption,
           "Village of");
  CHECK_EQ(Find("city_tab_population_bound", Thread).Caption, "Sargot");

  // neither, and the line is blank again
  Tab.ShowBuildings(CityBuildingsEvent({}, ClassCounts{}, 0));
  CHECK_EQ(Find("city_tab_population_bound_label", Thread).Caption, "");
  CHECK_EQ(Find("city_tab_population_bound", Thread).Caption, "");
  // still in its box, above the actions
  const UiElement& Bound = Find("city_tab_population_bound", Thread);
  const UiElement& Box = Find("city_tab_population", Thread);
  CHECK_LE(Bound.Top + Bound.Height, Box.Top + Box.Height);
  CHECK_LE(Box.Top + Box.Height, Find("city_tab_actions", Thread).Top);
}

TEST_CASE("City management tab - the market shows each good's net a "
          "minute, green above none and red below") {
  const int Thread = NextThreadNumber();
  EventBus Bus;
  EventQueue Inbox{&Bus};
  CityManagementTab Tab{Thread};
  Tab.Listen(Bus, &Inbox, nullptr);
  Tab.ShowFor(std::string("Sargot"));
  MarketReport Report;
  Report.Goods = TestGoods();
  Report.Stock = Rates();
  Report.Supply = Rates({{kWood, 150}, {kIron, 25}});
  Report.Demand = Rates({{kWood, 100}, {kIron, 50}, {kStone, 0}});
  Report.Prices = Rates();
  Tab.ShowResources(Report);
  Overlays();
  CHECK_EQ(Find("city_market_heading_net", Thread).Caption, "Net");
  const UiElement& Wood = Find("city_market_0_net", Thread);
  CHECK_EQ(Wood.Caption, "+0.5");
  CHECK_EQ(Wood.TextColour, "#6FCF6F");
  const UiElement& Iron = Find("city_market_2_net", Thread);
  CHECK_EQ(Iron.Caption, "-0.25");
  CHECK_EQ(Iron.TextColour, "#E06060");
  const UiElement& Stone = Find("city_market_1_net", Thread);
  CHECK_EQ(Stone.Caption, "0");
  CHECK_EQ(Stone.TextColour, "");

  // and back when it turns
  Report.Supply[kIron] = 50;
  Tab.ShowResources(Report);
  Overlays();
  CHECK_EQ(Find("city_market_2_net", Thread).TextColour, "");
}

// --------------------------------------------------------------- storage

TEST_CASE("Storage - an owned city keeps no more than it can store of what "
          "it wants, and lets the rest go") {
  entt::registry Registry;
  // 3 stone a minute wanted keeps 30, but the town can store only 10, and
  // the quarry wants none, though the town is short
  const entt::entity Quarry = StoreCity(&Registry, 10, 30, 0);
  const entt::entity Town = StoreCity(&Registry, 10, 30, 3);
  WorkBuildings(&Registry);
  CHECK_EQ(StoneIn(Registry, Town), 10);
  CHECK_EQ(StoneIn(Registry, Quarry), 0);
}

TEST_CASE("Storage - a city with no owner loses what it can't store") {
  entt::registry Registry;
  const entt::entity Hoard = StoreCity(&Registry, 10, 30, 0, false);
  const entt::entity Wanting = StoreCity(&Registry, 10, 30, 1, false);
  WorkBuildings(&Registry);
  CHECK_EQ(StoneIn(Registry, Hoard), 10);
  CHECK_EQ(StoneIn(Registry, Wanting), 10);
  // and with no limit, keeps it all
  entt::registry Free;
  const entt::entity Unlimited =
      StoreCity(&Free, kNoStorageLimit, 30, 0, false);
  WorkBuildings(&Free);
  CHECK_EQ(StoneIn(Free, Unlimited), 30);
}

TEST_CASE("Storage - a finished project adds to what a city can store, but "
          "not to a city with no limit") {
  entt::registry Registry;
  for (const int32_t Storage : {10, kNoStorageLimit}) {
    const entt::entity Town = Registry.create();
    Registry.emplace<CityStockComponent>(Town,
                                         StartingStock(TestGoods(), Storage));
    CityProjectSpec Warehouse{"warehouse", "WAREHOUSE", 1, 0};
    Warehouse.Storage = 5;
    Registry.emplace<CityBuildingsComponent>(Town).Built = kWorkPerUnit;
    auto& Projects = Registry.emplace<CityProjectsComponent>(Town);
    Projects.Available = {Warehouse};
    REQUIRE(Projects.Start("warehouse"));
  }
  AdvanceCityProjects(&Registry);
  std::vector<int32_t> Storages;
  for (const entt::entity Town : Registry.view<CityStockComponent>()) {
    Storages.push_back(Registry.get<CityStockComponent>(Town).Storage);
  }
  std::sort(Storages.begin(), Storages.end());
  CHECK_EQ(Storages, std::vector<int32_t>{15, kNoStorageLimit});
}

TEST_CASE("Storage - a blueprint's storage, and its projects', are read, "
          "none without them, and refused below zero") {
  std::string Why;
  const std::optional<EntityCatalogue> Read = CatalogueWith(
      R"(, "storage": 50, "projects": [ { "name": "w", "label": "W",
      "points": 1, "capacity": 0, "storage": 7 } ])",
      &Why);
  REQUIRE_MESSAGE(Read.has_value(), Why);
  CHECK_EQ(Read->Find("town")->Storage, 50);
  CHECK_EQ(Read->Find("town")->Projects[0].Storage, 7);
  const std::optional<EntityCatalogue> Bare = CatalogueWith(
      R"(, "projects": [ { "name": "w", "label": "W", "points": 1,
      "capacity": 0 } ])",
      &Why);
  REQUIRE_MESSAGE(Bare.has_value(), Why);
  CHECK_EQ(Bare->Find("town")->Storage, kNoStorageLimit);
  CHECK_EQ(Bare->Find("town")->Projects[0].Storage, 0);

  CHECK(RefusedSaying(R"(, "storage": -1)", "storage"));
  CHECK(RefusedSaying(R"(, "storage": "lots")", "wrong type"));
  CHECK(RefusedSaying(R"(, "projects": [ { "name": "w", "label": "W",
      "points": 1, "capacity": 0, "storage": -1 } ])",
                      "storage"));
}

TEST_CASE("Storage - a city's storage, and its projects', go over the wire "
          "with its command") {
  SpawnCityCommand Town("n", "", "e", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
                        {BiomeType::Plains}, 30, 2);
  Town.Storage = 77;
  CityProjectSpec Warehouse{"w", "W", 1, 0};
  Warehouse.Storage = 9;
  Town.Projects = {Warehouse};
  std::vector<uint8_t> Wire;
  CommandCodec::Encode(QueuedCommand{1, 2, 0, Town}, &Wire);
  size_t Offset = 0;
  const std::optional<QueuedCommand> Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  const auto& City = std::get<SpawnCityCommand>(Got->Command);
  CHECK_EQ(City.Storage, 77);
  REQUIRE_EQ(City.Projects.size(), 1u);
  CHECK_EQ(City.Projects[0].Storage, 9);
}

TEST_CASE("Storage - the game's city stores a limited amount, and can build "
          "more room") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const EntityBlueprint* City = Game->Find("city");
  REQUIRE(City != nullptr);
  CHECK_GT(City->Storage, 0);
  CHECK_NE(City->Storage, kNoStorageLimit);
  bool Adds = false;
  for (const CityProjectSpec& Project : City->Projects) {
    Adds = Adds || Project.Storage > 0;
  }
  CHECK(Adds);
}
