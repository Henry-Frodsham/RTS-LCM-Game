// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include <entt/entt.hpp>

#include "DetachedRenderQueue.h"
#include "TestPlayerInbox.h"
#include "TestResources.h"
#include "core/ErrorReporter.h"
#include "input/ActionCommand.h"
#include "render/RenderSystem.h"
#include "sim/CityBuildings.h"
#include "sim/CityPopulation.h"
#include "sim/ECSHelper.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "ui/CityManagementTab.h"
#include "ui/OverlayController.h"

// what a city's people buy: how a blueprint sets each class's needs in
// strata, how far down them each class's savings and the stock left after
// the buildings go, how that paces the city's growth, and how the player is
// shown a class going short

namespace {
constexpr auto kUnskilled = static_cast<std::size_t>(SocialClass::Unskilled);
constexpr auto kSkilled = static_cast<std::size_t>(SocialClass::Skilled);
constexpr auto kNoble = static_cast<std::size_t>(SocialClass::Noble);
constexpr auto kWealthy = static_cast<std::size_t>(SocialClass::Wealthy);
constexpr int kTicksPerMinute = 1200;
constexpr int32_t kHalf = kWholeShare / 2;

// a placed city of Heads, each class needing Needs a head a minute with
// kRich saved, working Buildings, with nothing in stock
entt::entity City(entt::registry* Registry, const ClassCounts& Heads,
                  const ClassNeeds& Needs,
                  const std::vector<BuildingSpec>& Buildings = {}) {
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Vec3::UnitY(), Vec3::UnitY());
  CityPopulationComponent People;
  People.Heads = Heads;
  People.Needs = Needs;
  People.Savings.fill(kRich);
  Registry->emplace<CityPopulationComponent>(Entity, People);
  Registry->emplace<CityStockComponent>(Entity, StartingStock(TestGoods()));
  BuildingsSpec Spec;
  Spec.Buildings = Buildings;
  Registry->emplace<CityBuildingsComponent>(Entity,
                                            StartingBuildings(Spec, {}));
  return Entity;
}

// every class needing nothing, but for each class and basic needs in Each
ClassNeeds Needing(
    std::initializer_list<std::pair<std::size_t, ResourceCounts>> Each) {
  ClassNeeds Needs{};
  for (const auto& [Class, Goods] : Each) Needs[Class] = Basic(Goods);
  return Needs;
}

// the unskilled each eating Meat hundredths a minute, and no other needs
ClassNeeds Eating(int32_t Meat) {
  return Needing({{kUnskilled, Rates({{kMeat, Meat}})}});
}

void Work(entt::registry* Registry, int Ticks) {
  for (int i = 0; i < Ticks; ++i) WorkBuildings(Registry);
}

// a catalogue with TestGoods and one city whose population has Needs
// (JSON), or the reason it was refused
std::optional<EntityCatalogue> CatalogueWith(const std::string& Needs,
                                             std::string* Why) {
  return EntityCatalogue::Parse(
      R"({ "destroy_label": "DES", )" + TestGoodsJson() + R"(
    "found_without_selection": [ "town" ],
    "blueprints": [ { "name": "town", "label": "TOWN", "archetype": "city",
      "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
      "units_per_minute": 0, "population": { "start": 10,
      "seconds_per_person": 10, "mix": { "unskilled": 100 } )" +
          Needs + " } } ] }",
      Why);
}

std::string Refusal(const std::string& Needs) {
  std::string Why;
  CHECK_FALSE(CatalogueWith(Needs, &Why).has_value());
  return Why;
}

OverlayController& Overlays() {
  RenderSystem& RS = RenderSystem::GetInstance();
  RS.Init();
  RS.RenderQueue->Dispatch();
  return *RS.GetOverlayController();
}

int NextThreadNumber() {
  static int Next = 1530;
  return Next++;
}

std::string Caption(const std::string& Name, int Thread) {
  const UiElement* Found =
      Overlays().GetModel().Find(Name + "_" + std::to_string(Thread));
  REQUIRE(Found != nullptr);
  return Found->Caption;
}
}  // namespace

// ----------------------------------------------------------- the blueprint

TEST_CASE("Needs - a blueprint's needs are read by class and stratum to the "
          "hundredth, substitutes joined by a bar, and what they leave out "
          "needs nothing") {
  std::string Why;
  const std::optional<EntityCatalogue> Catalogue = CatalogueWith(
      R"(, "needs": { "unskilled": { "basic": { "meat": 0.06 } },
          "noble": { "basic": { "meat|fur": 0.08 },
                     "luxury": { "fur": 0.05, "tools": 0.01 } } })",
      &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  const ClassNeeds& Needs = Catalogue->Find("town")->Population.Needs;
  CHECK_EQ(Needs[kUnskilled], Basic(Rates({{kMeat, 6}})));
  CHECK_EQ(Needs[kNoble][0], std::vector<NeedSpec>{{{kMeat, kFur}, 8}});
  CHECK(Needs[kNoble][1].empty());
  CHECK_EQ(Needs[kNoble][2],
           std::vector<NeedSpec>{{{kFur}, 5}, {{kTools}, 1}});
  CHECK_EQ(Needs[kSkilled], Strata{});

  const std::optional<EntityCatalogue> Bare = CatalogueWith("", &Why);
  REQUIRE_MESSAGE(Bare.has_value(), Why);
  CHECK_EQ(Bare->Find("town")->Population.Needs, ClassNeeds{});
}

TEST_CASE("Needs - a blueprint's needs are refused when they can't be met") {
  const auto Says = [](const std::string& Why, const char* Part) {
    const bool Found = Why.find(Part) != std::string::npos;
    if (!Found) MESSAGE(Why);
    return Found;
  };
  const auto Noble = [](const std::string& Needs) {
    return Refusal(R"(, "needs": { "noble": )" + Needs + " }");
  };
  CHECK(Says(Refusal(R"(, "needs": 3)"), "not an object"));
  CHECK(Says(Refusal(R"(, "needs": { "serf": {} })"), "serf"));
  CHECK(Says(Noble("[ 1 ]"), "not an object"));
  CHECK(Says(Noble(R"({ "basics": { "meat": 1 } })"), "basics"));
  CHECK(Says(Noble(R"({ "basic": 3 })"), "not an object"));
  CHECK(Says(Noble(R"({ "basic": { "gold": 1 } })"), "gold"));
  CHECK(Says(Noble(R"({ "basic": { "meat|gold": 1 } })"), "gold"));
  CHECK(Says(Noble(R"({ "basic": { "meat|": 1 } })"), "none of"));
  CHECK(Says(Noble(R"({ "basic": { "meat": -1 } })"), "out of range"));
  CHECK(Says(Noble(R"({ "basic": { "meat": "lots" } })"), "wrong type"));
}

TEST_CASE("Needs - the game's people all eat first, meat or what stands in "
          "for it, and the better off want more than food") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const std::optional<std::size_t> Meat =
      FindResource(Game->Resources(), "meat");
  REQUIRE(Meat.has_value());
  const ClassNeeds& Needs = Game->Find("city")->Population.Needs;
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    CAPTURE(kSocialClassNames[c].Key);
    // food first, of which meat is one
    REQUIRE_FALSE(Needs[c][0].empty());
    const std::vector<int32_t>& Food = Needs[c][0][0].Goods;
    CHECK_NE(std::find(Food.begin(), Food.end(), static_cast<int32_t>(*Meat)),
             Food.end());
    CHECK_GT(Needs[c][0][0].Amount, 0);
  }
  for (const std::size_t Class : {kSkilled, kNoble}) {
    const bool WantsMore = !Needs[Class][1].empty() || !Needs[Class][2].empty();
    CHECK(WantsMore);
  }
}

// ---------------------------------------------------------------- meeting

TEST_CASE("Needs - people use up their needs from the stock a minute, and "
          "go short once it runs out") {
  entt::registry Registry;
  // 2 heads eating a meat a minute each
  const entt::entity Town = City(&Registry, {2, 0, 0, 0, 0}, Eating(100));
  CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  const CityPopulationComponent& People =
      Registry.get<CityPopulationComponent>(Town);
  Stock.Stock[kMeat] = 3;
  Work(&Registry, kTicksPerMinute);
  CHECK_EQ(Stock.Stock[kMeat], 1);
  CHECK_EQ(People.Met[kUnskilled], kWholeShare);
  CHECK_EQ(Stock.Demand[kMeat], 200);
  // a class that needs nothing has all it needs
  CHECK_EQ(People.Met[kNoble], kWholeShare);

  // the last meat lasts half a minute, then none is eaten, but all wanted
  Work(&Registry, kTicksPerMinute);
  CHECK_EQ(Stock.Stock[kMeat], 0);
  CHECK_EQ(People.Met[kUnskilled], 0);
  CHECK_EQ(Stock.Demand[kMeat], 200);
  CHECK_EQ(Stock.Prices[kMeat], TestGoods()[kMeat].BasePrice * kPriceSwing);
}

TEST_CASE("Needs - a scarce good is shared among the classes by what each "
          "wants, and a class is as well off as its scarcest good") {
  entt::registry Registry;
  // a tick wants 100 meat of the unskilled, 100 of the nobles, and 100 fur
  // of the nobles
  const entt::entity Town = City(
      &Registry, {1, 0, 1, 0, 0},
      Needing({{kUnskilled, Rates({{kMeat, 100}})},
               {kNoble, Rates({{kMeat, 100}, {kFur, 100}})}}));
  CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  // a tick's worth of meat for one of them, and half of the fur
  Stock.Stock[kMeat] = 1;
  Stock.Used[kMeat] = int64_t{100} * kTicksPerMinute - 100;
  Stock.Stock[kFur] = 1;
  Stock.Used[kFur] = int64_t{100} * kTicksPerMinute - 50;
  Work(&Registry, 1);
  const CityPopulationComponent& People =
      Registry.get<CityPopulationComponent>(Town);
  CHECK_EQ(People.Met[kUnskilled], kHalf);
  CHECK_EQ(People.Met[kNoble], kHalf);
  CHECK_EQ(Stock.Stock[kMeat], 0);
  CHECK_EQ(Stock.Stock[kFur], 0);
  CHECK_EQ(People.MetOverall(), kHalf);

  // with the meat for both and still half the fur, the nobles stay at half
  Stock.Stock[kMeat] = 10;
  Stock.Stock[kFur] = 1;
  Stock.Used[kFur] = int64_t{100} * kTicksPerMinute - 50;
  Work(&Registry, 1);
  CHECK_EQ(People.Met[kUnskilled], kWholeShare);
  CHECK_EQ(People.Met[kNoble], kHalf);
}

TEST_CASE("Needs - jobs take from the stock before the people do") {
  entt::registry Registry;
  // 2 skilled makers using half a meat a minute each, and 2 unskilled
  // eating a meat a minute each
  BuildingSpec Cook;
  Cook.Name = Cook.Label = "cook";
  Cook.Staff[static_cast<std::size_t>(SocialClass::Skilled)] = 1;
  Cook.Levels = 2;
  Cook.Inputs = Rates({{kMeat, 50}});
  Cook.PerMinute = Rates({{kBones, 50}});
  Cook.Upkeep = Rates();
  const entt::entity Town =
      City(&Registry, {2, 2, 0, 0, 0}, Eating(100), {Cook});
  CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  // 200 left: the cooks take their 100 of it first, the people half of
  // their 200
  Stock.Stock[kMeat] = 1;
  Stock.Used[kMeat] = int64_t{100} * kTicksPerMinute - 200;
  Work(&Registry, 1);
  CHECK_EQ(Stock.Stock[kMeat], 0);
  CHECK_EQ(Stock.Supply[kBones], 100);
  CHECK_EQ(Stock.Demand[kMeat], 300);
  CHECK_EQ(Registry.get<CityPopulationComponent>(Town).Met[kUnskilled],
           kHalf);
}

TEST_CASE("Needs - the state hash sees how well each class is met") {
  entt::registry A;
  entt::registry B;
  for (entt::registry* Registry : {&A, &B}) {
    City(Registry, {3, 0, 0, 0, 0}, Eating(10));
  }
  Work(&A, 10);
  Work(&B, 10);
  CHECK_EQ(HashSimulation(A), HashSimulation(B));
  B.get<CityPopulationComponent>(B.view<CityPopulationComponent>().front())
      .Met[kSkilled] -= 1;
  CHECK_NE(HashSimulation(A), HashSimulation(B));
}

// ----------------------------------------------------------------- strata

namespace {
// one unskilled head needing a meat, then tools, then fur a minute, its
// stock full of each and its savings Saved
entt::entity Climber(entt::registry* Registry, int64_t Saved) {
  ClassNeeds Needs{};
  Needs[kUnskilled][0] = {{{kMeat}, 100}};
  Needs[kUnskilled][1] = {{{kTools}, 100}};
  Needs[kUnskilled][2] = {{{kFur}, 100}};
  const entt::entity Town = City(Registry, {1, 0, 0, 0, 0}, Needs);
  Registry->get<CityPopulationComponent>(Town).Savings[kUnskilled] = Saved;
  CityStockComponent& Stock = Registry->get<CityStockComponent>(Town);
  for (const std::size_t Good : {kMeat, kTools, kFur}) Stock.Stock[Good] = 9;
  return Town;
}
}  // namespace

TEST_CASE("Needs - a class buys down its strata as far as its savings go, "
          "pays for what it buys, and lives as well as how far it gets") {
  // a tick of meat at 15 is 1500, of tools at 60 6000: enough for the
  // meat and half the tools
  entt::registry Registry;
  const entt::entity Town = Climber(&Registry, 1500 + 3000);
  Work(&Registry, 1);
  const CityPopulationComponent& People =
      Registry.get<CityPopulationComponent>(Town);
  const CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  CHECK_EQ(People.Savings[kUnskilled], 0);
  CHECK_EQ(People.Met[kUnskilled], kWholeShare);
  CHECK_EQ(People.Living[kUnskilled], kWholeShare + kHalf);
  CHECK_EQ(Stock.Demand[kMeat], 100);
  CHECK_EQ(Stock.Demand[kTools], 50);
  CHECK_EQ(Stock.Demand[kFur], 0);

  // rich, it buys all three
  entt::registry Rich;
  const entt::entity Wealthy = Climber(&Rich, kRich);
  Work(&Rich, 1);
  const CityPopulationComponent& Well =
      Rich.get<CityPopulationComponent>(Wealthy);
  CHECK_EQ(Well.Living[kUnskilled], 3 * kWholeShare);
  CHECK_EQ(Well.Savings[kUnskilled], kRich - 1500 - 6000 - 2000);
}

TEST_CASE("Needs - a class with nothing saved buys nothing, and lacks its "
          "first basic good") {
  entt::registry Registry;
  const entt::entity Town = Climber(&Registry, 0);
  Work(&Registry, 1);
  const CityPopulationComponent& People =
      Registry.get<CityPopulationComponent>(Town);
  CHECK_EQ(People.Met[kUnskilled], 0);
  CHECK_EQ(People.Living[kUnskilled], 0);
  CHECK_EQ(People.Lacking[kUnskilled], static_cast<int32_t>(kMeat));
  CHECK_EQ(Registry.get<CityStockComponent>(Town).Demand[kMeat], 0);
  CHECK_EQ(Registry.get<CityStockComponent>(Town).Used[kMeat], 0);
}

TEST_CASE("Needs - a class pays only for what the stock had, and a stratum "
          "it can't wholly have still counts for what it got") {
  entt::registry Registry;
  const entt::entity Town = Climber(&Registry, kRich);
  CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  // half a tick of meat left
  Stock.Stock[kMeat] = 1;
  Stock.Used[kMeat] = int64_t{100} * kTicksPerMinute - 50;
  Work(&Registry, 1);
  const CityPopulationComponent& People =
      Registry.get<CityPopulationComponent>(Town);
  CHECK_EQ(People.Met[kUnskilled], kHalf);
  CHECK_EQ(People.Lacking[kUnskilled], static_cast<int32_t>(kMeat));
  CHECK_EQ(People.Living[kUnskilled], kHalf + 2 * kWholeShare);
  CHECK_EQ(People.Savings[kUnskilled], kRich - 750 - 6000 - 2000);
}

TEST_CASE("Needs - a need is spread over its substitutes by the inverse of "
          "their prices, so the cheaper take more") {
  ClassNeeds Needs{};
  Needs[kUnskilled][0] = {{{kFur, kMeat}, 100}};
  // fur is 20; meat at 15 weighs 1/15 against fur's 1/20, and so on
  for (const auto [MeatPrice, Fur, Meat] :
       {std::tuple{15, 42, 58}, std::tuple{20, 50, 50},
        std::tuple{30, 60, 40}}) {
    CAPTURE(MeatPrice);
    entt::registry Registry;
    const entt::entity Town = City(&Registry, {1, 0, 0, 0, 0}, Needs);
    CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
    Stock.Stock[kMeat] = Stock.Stock[kFur] = 9;
    Stock.Prices[kMeat] = MeatPrice;
    Work(&Registry, 1);
    CHECK_EQ(Stock.Demand[kFur], Fur);
    CHECK_EQ(Stock.Demand[kMeat], Meat);
  }
}

// ----------------------------------------------------------------- growth

TEST_CASE("Needs - the share met weighs each class by its heads, and is "
          "whole with no one") {
  CityPopulationComponent People;
  CHECK_EQ(People.MetOverall(), kWholeShare);
  People.Heads = {3, 1, 0, 0, 0};
  People.Met[kUnskilled] = 0;
  CHECK_EQ(People.MetOverall(), kWholeShare / 4);
  // a class with no heads counts for nothing, however short it is
  People.Met[kNoble] = 0;
  CHECK_EQ(People.MetOverall(), kWholeShare / 4);
}

TEST_CASE("Needs - a city grows as fast as its needs are met, and not at "
          "all with none of them met") {
  PopulationSpec Spec;
  Spec.Start = 4;
  Spec.Mix = {100, 0, 0, 0, 0};
  Spec.SecondsPerPerson = 1.f;
  // a head every 20 ticks with its needs met
  const auto TicksToGrow = [&Spec](int32_t Met) {
    entt::registry Registry;
    const entt::entity Town = Registry.create();
    CityPopulationComponent& People =
        Registry.emplace<CityPopulationComponent>(Town,
                                                  StartingPopulation(Spec));
    People.Met[kUnskilled] = Met;
    for (int Tick = 1; Tick <= 1000; ++Tick) {
      GrowCities(&Registry);
      if (People.Total() > Spec.Start) return Tick;
    }
    return 0;
  };
  CHECK_EQ(TicksToGrow(kWholeShare), 20);
  CHECK_EQ(TicksToGrow(kHalf), 40);
  CHECK_EQ(TicksToGrow(kWholeShare / 4), 80);
  CHECK_EQ(TicksToGrow(0), 0);
}

// ---------------------------------------------------------------- the player

TEST_CASE("Needs - the player is sent how well each class of their city "
          "is met") {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory(&Registry, &Reporter, {&NoRenderer.Queue, nullptr});
  TestPlayerInbox Inbox;
  std::string Why;
  const std::optional<EntityCatalogue> Catalogue = CatalogueWith(
      R"(, "needs": { "unskilled": { "basic": { "meat": 1 } } })", &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  Factory.SetCatalogue(*Catalogue);
  Inbox.RegisterWith(&Factory, 1);
  const Vec3 At(0.f, 1.f, 0.f);
  const entt::entity Town = Factory.SpawnFromBlueprint(
      SpawnBlueprintCommand("town", "n", "e", At, At, BiomeType::Plains, 1));
  const bool Placed = Town != entt::null;
  REQUIRE(Placed);
  Factory.Apply(SelectAtCursorCommand(
      1, SimRay(At + Vec3::UnitY(), -Vec3::UnitY()), false));
  Inbox.TakeSelectionResults();

  // with nothing saved, they can buy none of it
  CHECK_EQ(Registry.get<CityPopulationComponent>(Town).Needs[kUnskilled],
           Basic(Rates({{kMeat, 100}})));
  Work(&Registry, 1);
  Factory.SendCityPopulations();
  const std::vector<ClassCounts> Met = Inbox.TakeMet();
  REQUIRE_EQ(Met.size(), 1u);
  CHECK_EQ(Met[0][kUnskilled], 0);
  CHECK_EQ(Met[0][kSkilled], kWholeShare);
}

TEST_CASE("City management tab - a class short of its needs shows the "
          "percent of them met, and a class with all of them shows none") {
  const int Thread = NextThreadNumber();
  CityManagementTab Tab(Thread);
  Tab.ShowFor(std::string("Sargot"));
  ClassCounts Met = AllMet();
  Met[kUnskilled] = 7350;
  Met[kSkilled] = kWholeShare - 1;
  Met[kNoble] = 0;
  Tab.ShowPopulation({40, 20, 5, 0, 25}, 500, Met);
  CHECK_EQ(Caption("city_tab_population_unskilled", Thread), "40 (73% met)");
  // short by a hair is still short
  CHECK_EQ(Caption("city_tab_population_skilled", Thread), "20 (99% met)");
  CHECK_EQ(Caption("city_tab_population_noble", Thread), "5 (0% met)");
  CHECK_EQ(Caption("city_tab_population_garrison", Thread), "25");
  CHECK_EQ(Caption("city_tab_population_total", Thread), "90 / 500");

  // nobody to go short
  Met[kWealthy] = 0;
  Tab.ShowPopulation({40, 20, 5, 0, 25}, 500, Met);
  CHECK_EQ(Caption("city_tab_population_wealthy", Thread), "0");

  Tab.ShowPopulation({40, 20, 5, 0, 25});
  CHECK_EQ(Caption("city_tab_population_unskilled", Thread), "40");
}
