// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "TestThreadIds.h"
#include "TestResources.h"
#include "core/EventBus.h"
#include "core/EventQueue.h"
#include "net/CommandCodec.h"
#include "render/RenderSystem.h"
#include "sim/CityBuildings.h"
#include "sim/CityResources.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "ui/CityManagementTab.h"
#include "ui/OverlayController.h"
#include "ui/UiStyle.h"
#include "ui/UiTable.h"

// a city's local economy: what its makers use up and its workers wear out,
// the supply and demand that comes of it, the prices those set, how a
// blueprint and the wire carry it, and the market window that shows it

namespace {
constexpr auto kSkilled = static_cast<std::size_t>(SocialClass::Skilled);
constexpr auto kPeasants = static_cast<std::size_t>(SocialClass::Peasants);
// a minute of 0.05 second ticks, and the work in a unit of a good: 100
// hundredths a minute for a minute (CityBuildings.cpp)
constexpr int kTicksPerMinute = 1200;

BuildingSpec Building(const char* Name, SocialClass Class, int32_t Fixed) {
  BuildingSpec Spec;
  Spec.Name = Name;
  Spec.Label = Name;
  Spec.Staff[static_cast<std::size_t>(Class)] = 1;
  Spec.Levels = Fixed;
  Spec.PerMinute = Spec.Inputs = Spec.Upkeep = Rates();
  return Spec;
}

// 2 toolmakers, each making half a tool a minute from half a wood and half
// an iron
BuildingSpec Toolmakers() {
  BuildingSpec Maker = Building("toolmaker", SocialClass::Skilled, 2);
  Maker.Inputs = Rates({{kWood, 50}, {kIron, 50}});
  Maker.PerMinute = Rates({{kTools, 50}});
  return Maker;
}

// 2 lumberjacks, each cutting a wood a minute and wearing out half a tool
BuildingSpec Lumberjacks() {
  BuildingSpec Cutter = Building("lumberjack", SocialClass::Peasants, 2);
  Cutter.PerMinute = Rates({{kWood, 100}});
  Cutter.Upkeep = Rates({{kTools, 50}});
  return Cutter;
}

// a placed city, so the state hash sees it, with 2 skilled and 2 peasants
// heads working Buildings, keeping WithoutUpkeep percent of their pace with
// none of their upkeep
entt::entity City(entt::registry* Registry,
                  const std::vector<BuildingSpec>& Buildings,
                  int32_t WithoutUpkeep = 100) {
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Vec3::UnitY(), Vec3::UnitY());
  CityPopulationComponent People;
  People.Heads[kSkilled] = 2;
  People.Heads[kPeasants] = 2;
  Registry->emplace<CityPopulationComponent>(Entity, People);
  Registry->emplace<CityStockComponent>(Entity, StartingStock(TestGoods()));
  BuildingsSpec Spec;
  Spec.WithoutUpkeep = WithoutUpkeep;
  Spec.Buildings = Buildings;
  Registry->emplace<CityBuildingsComponent>(Entity,
                                            StartingBuildings(Spec, {}));
  return Entity;
}

void Work(entt::registry* Registry, int Ticks) {
  for (int i = 0; i < Ticks; ++i) {
    WorkBuildings(Registry);
  }
}

// the game's good called Key
std::size_t GameGood(const EntityCatalogue& Game, const char* Key) {
  const std::optional<std::size_t> Index = FindResource(Game.Resources(), Key);
  REQUIRE_MESSAGE(Index.has_value(), Key);
  return *Index;
}

const BuildingSpec* Named(const BuildingsSpec& Spec, const std::string& Name) {
  for (const BuildingSpec& Each : Spec.Buildings) {
    if (Each.Name == Name) return &Each;
  }
  return nullptr;
}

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

struct MarketTab {
  int Thread = NextThreadNumber();
  EventBus Bus;
  EventQueue Inbox{&Bus};
  CityManagementTab Tab{Thread};

  MarketTab() { Tab.Listen(Bus, &Inbox, nullptr); }

  const UiElement& Find(const std::string& Name) const {
    const UiElement* Found =
        Overlays().GetModel().Find(Name + "_" + std::to_string(Thread));
    REQUIRE(Found != nullptr);
    return *Found;
  }
};
}  // namespace

// ---------------------------------------------------------------- prices

TEST_CASE("Market - a price is its base when a market holds its target and "
          "its flows balance, and moves with the square root of what is "
          "wanted over offered") {
  // the target kept backs the offered side with what it holds, so a market
  // holding its 10 minutes of demand prices its flows alone
  CHECK_EQ(MarketPrice(60, 200, 200, 20), 42);
  CHECK_EQ(MarketPrice(60, 100, 200, 20), 48);
  CHECK_EQ(MarketPrice(60, 200, 100, 10), 34);
  CHECK_EQ(MarketPrice(60, 300, 200, 20), 37);
}

TEST_CASE("Market - a market kept nothing wants its coverage back, so what "
          "it wants doubles, and the square root halves the swings") {
  CHECK_EQ(MarketPrice(60, 100, 200, 0), 120);
  CHECK_EQ(MarketPrice(60, 200, 100, 0), 60);
  CHECK_EQ(MarketPrice(60, 100, 400, 0), 169);
  CHECK_EQ(MarketPrice(60, 400, 100, 0), 42);
}

TEST_CASE("Market - a price stays between a quarter of its base and four "
          "times it, and never below 1") {
  CHECK_EQ(MarketPrice(60, 1, 1000, 0), 240);
  CHECK_EQ(MarketPrice(60, 1000, 1, 0), 15);
  CHECK_EQ(MarketPrice(60, 0, 100, 0), 240);
  CHECK_EQ(MarketPrice(60, 100, 0, 0), 15);
  CHECK_EQ(MarketPrice(2, 100, 0, 0), 1);
  // nothing offered and nothing wanted leaves it where it starts
  CHECK_EQ(MarketPrice(60, 0, 0, 0), 60);
}

TEST_CASE("Market - a stock counts towards supply as though sold over ten "
          "minutes, its shortfall against what it wants kept towards demand "
          "the same way, and negatives count as none") {
  // 20 kept is 2 a minute, 200 hundredths, and 2 wanted a minute wants 20
  CHECK_EQ(MarketPrice(60, 0, 200, 20), 60);
  CHECK_EQ(MarketPrice(60, 100, 200, 10), 73);
  // 10 short of the 20 it wants kept is a unit a minute more wanted
  CHECK_EQ(MarketPrice(60, 0, 200, 10), 103);
  CHECK_EQ(MarketPrice(60, 0, 0, 20), 15);
  CHECK_EQ(MarketPrice(60, -100, 200, -5), 240);
  CHECK_EQ(MarketPrice(60, 100, -200, 0), 15);
}

// ---------------------------------------------------------------- making

TEST_CASE("Market - makers use up their inputs a minute, and make nothing "
          "once the stock can't cover them") {
  entt::registry Registry;
  const entt::entity Town = City(&Registry, {Toolmakers()});
  CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  Stock.Stock[kWood] = 3;
  Stock.Stock[kIron] = 5;
  Work(&Registry, kTicksPerMinute * 3 - 1);
  CHECK_EQ(Stock.Stock[kTools], 2);
  CHECK_EQ(Stock.Stock[kWood], 1);
  Work(&Registry, 1);
  CHECK_EQ(Stock.Stock[kTools], 3);
  CHECK_EQ(Stock.Stock[kWood], 0);
  CHECK_EQ(Stock.Stock[kIron], 2);
  CHECK_EQ(Stock.Supply[kTools], 100);

  // out of wood: nothing more made, nor iron used, but both still wanted
  Work(&Registry, kTicksPerMinute * 2);
  CHECK_EQ(Stock.Stock[kTools], 3);
  CHECK_EQ(Stock.Stock[kIron], 2);
  CHECK_EQ(Stock.Supply[kTools], 0);
  CHECK_EQ(Stock.Demand[kWood], 100);
  CHECK_EQ(Stock.Demand[kIron], 100);
  CHECK_EQ(Stock.Prices[kWood], TestGoods()[kWood].BasePrice * kPriceSwing);
}

TEST_CASE("Market - makers short of their inputs work the share of the "
          "tick their stock covers") {
  entt::registry Registry;
  const entt::entity Town = City(&Registry, {Toolmakers()});
  CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  // half a tick's wood left: the toolmakers want 100 work a tick of it
  Stock.Stock[kWood] = 1;
  Stock.Used[kWood] = kWorkPerUnit - 50;
  Stock.Stock[kIron] = 5;
  Work(&Registry, 1);
  CHECK_EQ(Stock.Stock[kWood], 0);
  CHECK_EQ(Stock.Used[kWood], 0);
  CHECK_EQ(Stock.Used[kIron], 50);
  CHECK_EQ(Stock.Progress[kTools], 50);
  CHECK_EQ(Stock.Supply[kTools], 50);
  // they want their whole inputs, met or not
  CHECK_EQ(Stock.Demand[kWood], 100);

  // with none at all they make nothing, and use none of what they have
  Work(&Registry, 1);
  CHECK_EQ(Stock.Used[kIron], 50);
  CHECK_EQ(Stock.Progress[kTools], 50);
  CHECK_EQ(Stock.Supply[kTools], 0);
}

TEST_CASE("Market - workers with none of their upkeep work at the pace "
          "their city keeps without it, and faster with some of it") {
  entt::registry Registry;
  const entt::entity Town = City(&Registry, {Lumberjacks()}, 50);
  CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  // 2 lumberjacks at half pace cut a wood a minute, not 2
  Work(&Registry, kTicksPerMinute * 2);
  CHECK_EQ(Stock.Stock[kWood], 2);
  CHECK_EQ(Stock.Supply[kWood], 100);
  CHECK_EQ(Stock.Demand[kTools], 100);

  // half a tick's tools: three quarters of their pace, and the half worn
  Stock.Stock[kTools] = 1;
  Stock.Used[kTools] = kWorkPerUnit - 50;
  const int64_t Before = Stock.Progress[kWood];
  Work(&Registry, 1);
  CHECK_EQ(Stock.Progress[kWood] - Before, 150);
  CHECK_EQ(Stock.Stock[kTools], 0);
  CHECK_EQ(Stock.Used[kTools], 0);

  // with all of their tools, their whole pace
  Stock.Stock[kTools] = 10;
  Work(&Registry, 1);
  CHECK_EQ(Stock.Supply[kWood], 200);
}

TEST_CASE("Market - a city keeping no pace without upkeep stops without it, "
          "and slower makers use up less") {
  entt::registry Stopped;
  const entt::entity Idle = City(&Stopped, {Lumberjacks()}, 0);
  Work(&Stopped, kTicksPerMinute);
  CHECK_EQ(Stopped.get<CityStockComponent>(Idle).Stock[kWood], 0);
  CHECK_EQ(Stopped.get<CityStockComponent>(Idle).Supply[kWood], 0);

  // toolmakers wearing tools they don't have, at half pace: half the wood
  // and iron used, half the tools made
  entt::registry Registry;
  BuildingSpec Maker = Toolmakers();
  Maker.Upkeep = Rates({{kFur, 100}});
  const entt::entity Town = City(&Registry, {Maker}, 50);
  CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  Stock.Stock[kWood] = 5;
  Stock.Stock[kIron] = 5;
  Work(&Registry, 1);
  CHECK_EQ(Stock.Used[kWood], 50);
  CHECK_EQ(Stock.Used[kIron], 50);
  CHECK_EQ(Stock.Progress[kTools], 50);
}

TEST_CASE("Market - a job that can't work wears out none of its upkeep") {
  entt::registry Registry;
  BuildingSpec Maker = Toolmakers();
  Maker.Upkeep = Rates({{kTools, 50}});
  const entt::entity Town = City(&Registry, {Maker}, 50);
  CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  Stock.Stock[kTools] = 5;
  Stock.Stock[kIron] = 5;
  // no wood
  Work(&Registry, kTicksPerMinute);
  CHECK_EQ(Stock.Stock[kTools], 5);
  CHECK_EQ(Stock.Used[kTools], 0);
  CHECK_EQ(Stock.Demand[kTools], 100);
}

TEST_CASE("Market - workers wear out their upkeep while there is any, and "
          "work on without it") {
  entt::registry Registry;
  const entt::entity Town = City(&Registry, {Lumberjacks()});
  CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  Stock.Stock[kTools] = 2;
  Work(&Registry, kTicksPerMinute * 2);
  CHECK_EQ(Stock.Stock[kTools], 0);
  CHECK_EQ(Stock.Stock[kWood], 4);
  Work(&Registry, kTicksPerMinute);
  CHECK_EQ(Stock.Stock[kTools], 0);
  CHECK_EQ(Stock.Stock[kWood], 6);
  CHECK_EQ(Stock.Demand[kTools], 100);
  CHECK_EQ(Stock.Supply[kWood], 200);
}

TEST_CASE("Market - what one job makes, the next one uses, and the prices "
          "follow") {
  entt::registry Registry;
  // lumberjacks first, so the wood they cut feeds the toolmakers
  const entt::entity Town = City(&Registry, {Lumberjacks(), Toolmakers()});
  CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  Stock.Stock[kIron] = 100;
  Work(&Registry, kTicksPerMinute * 10);
  // 2 wood cut and 1 used a minute, the toolmakers waiting on the first.
  // the tools they make are worn out as fast, all but the last one
  CHECK_EQ(Stock.Stock[kWood], 11);
  CHECK_EQ(Stock.Stock[kIron], 91);
  CHECK_EQ(Stock.Stock[kTools], 1);
  CHECK_EQ(Stock.Supply[kTools], 100);
  CHECK_EQ(Stock.Demand[kTools], 100);
  CHECK_EQ(Stock.Supply[kWood], 200);
  CHECK_EQ(Stock.Demand[kWood], 100);
  // supply meets demand, and the one tool kept, 9 short of the 10 the
  // market wants, is a shade dear
  CHECK_EQ(Stock.Prices[kTools], 78);
  // wood made twice as fast as it is wanted, with 11 kept, is cheap, iron
  // kept for 91 minutes a third off, its glut damped like any other swing,
  // and fur, which nothing makes or wants, stays at its base
  CHECK_EQ(Stock.Prices[kWood], 5);
  CHECK_EQ(Stock.Prices[kIron], 8);
  CHECK_EQ(Stock.Prices[kFur], TestGoods()[kFur].BasePrice);
}

TEST_CASE("Market - a job's rate for a good past the end of its list is "
          "none, and a rate for a good the city doesn't know is ignored") {
  entt::registry Registry;
  // rates for wood only: no upkeep, and nothing past wood made
  BuildingSpec Cutter = Lumberjacks();
  Cutter.PerMinute = {100};
  Cutter.Upkeep.clear();
  const entt::entity Town = City(&Registry, {Cutter});
  Work(&Registry, kTicksPerMinute);
  const CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  CHECK_EQ(Stock.Stock[kWood], 2);
  CHECK_EQ(Stock.Demand[kTools], 0);
  CHECK_EQ(Stock.Stock.size(), TestGoods().size());

  // a city that knows no goods makes, wants and prices nothing
  entt::registry Bare;
  const entt::entity Goodless = City(&Bare, {Lumberjacks(), Toolmakers()});
  Bare.replace<CityStockComponent>(Goodless, StartingStock({}));
  Work(&Bare, kTicksPerMinute);
  CHECK(Bare.get<CityStockComponent>(Goodless).Stock.empty());
  CHECK(Bare.get<CityStockComponent>(Goodless).Prices.empty());
}

TEST_CASE("Market - two simulations trade alike, and the state hash sees "
          "what is used up") {
  entt::registry A;
  entt::registry B;
  for (entt::registry* Registry : {&A, &B}) {
    const entt::entity Town = City(Registry, {Lumberjacks(), Toolmakers()});
    Registry->get<CityStockComponent>(Town).Stock[kIron] = 50;
  }
  Work(&A, 4000);
  Work(&B, 4000);
  CHECK_EQ(HashSimulation(A), HashSimulation(B));
  const entt::entity Town = B.view<CityStockComponent>().front();
  B.get<CityStockComponent>(Town).Used[kIron] += 1;
  CHECK_NE(HashSimulation(A), HashSimulation(B));
}

// ----------------------------------------------------------- the blueprint

TEST_CASE("Market - the game's skilled make tools from wood and iron, "
          "weapons from iron and armour, and its workers wear them out") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const BuildingsSpec& Spec = Game->Find("city")->Buildings;
  // a worker without upkeep slows down, but doesn't stop
  CHECK_GT(Spec.WithoutUpkeep, 0);
  CHECK_LT(Spec.WithoutUpkeep, 100);
  const std::size_t Wood = GameGood(*Game, "wood");
  const std::size_t Iron = GameGood(*Game, "iron");
  const std::size_t Tool = GameGood(*Game, "tools");
  const std::size_t Weapon = GameGood(*Game, "weapons");
  const std::size_t Armours = GameGood(*Game, "armour");
  const BuildingSpec* Tools = Named(Spec, "toolmaker");
  const BuildingSpec* Weapons = Named(Spec, "weaponsmith");
  const BuildingSpec* Armour = Named(Spec, "armourer");
  REQUIRE(Tools != nullptr);
  REQUIRE(Weapons != nullptr);
  REQUIRE(Armour != nullptr);
  for (const BuildingSpec* Maker : {Tools, Weapons, Armour}) {
    CHECK_GT(Maker->Staff[static_cast<std::size_t>(SocialClass::Skilled)], 0);
    CHECK_GT(Maker->Inputs[Iron], 0);
  }
  CHECK_GT(Tools->Inputs[Wood], 0);
  CHECK_GT(Tools->PerMinute[Tool], 0);
  CHECK_EQ(Weapons->Inputs[Wood], 0);
  CHECK_GT(Weapons->PerMinute[Weapon], 0);
  CHECK_GT(Armour->PerMinute[Armours], 0);
  for (const BuildingSpec& Each : Spec.Buildings) {
    if (Each.Staff[static_cast<std::size_t>(SocialClass::Peasants)] > 0) {
      CHECK_GT(Each.Upkeep[Tool], 0);
    }
    if (Each.Staff[static_cast<std::size_t>(SocialClass::Garrison)] > 0) {
      CHECK_GT(Each.Upkeep[Weapon], 0);
    }
  }
  CHECK_GT(Named(Spec, "guard_post")->Upkeep[Armours], 0);
}

TEST_CASE("Market - the game's city starting out wants tools, weapons, "
          "armour and iron, and prices every good within its bounds") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const EntityBlueprint* Blueprint = Game->Find("city");
  entt::registry Registry;
  const entt::entity Town = Registry.create();
  Registry.emplace<CityPopulationComponent>(
      Town, StartingPopulation(Blueprint->Population));
  Registry.emplace<CityStockComponent>(Town, StartingStock(Game->Resources()));
  BiomeCounts Plains{};
  Plains[static_cast<std::size_t>(BiomeType::Plains)] = 19;
  Registry.emplace<CityBuildingsComponent>(
      Town, StartingBuildings(Blueprint->Buildings, Plains));
  Work(&Registry, kTicksPerMinute);
  const CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  for (const char* Good : {"tools", "weapons", "armour", "iron"}) {
    CHECK_GT(Stock.Demand[GameGood(*Game, Good)], 0);
  }
  REQUIRE_FALSE(Game->Resources().empty());
  for (std::size_t r = 0; r < Game->Resources().size(); ++r) {
    const int32_t Base = Game->Resources()[r].BasePrice;
    CHECK_GE(Stock.Prices[r], Base / kPriceSwing);
    CHECK_LE(Stock.Prices[r], Base * kPriceSwing);
  }
}

TEST_CASE("Market - a blueprint's inputs and upkeep are read to the "
          "hundredth, refused for goods there are none of, and go over the "
          "wire") {
  const std::string Json = R"({ "destroy_label": "DES", )" +
                           TestGoodsJson() + R"(
    "found_without_selection": [ "town" ],
    "blueprints": [ { "name": "town", "label": "TOWN", "archetype": "city",
      "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
      "units_per_minute": 0, "buildings": { "rings": 0, "list": [
        { "name": "smith", "label": "Smith", "staff": { "skilled": 1 }, "levels": 2,
          "inputs": { "iron": 0.5 }, "per_minute": { "weapons": 0.25 },
          "upkeep": { "tools": 0.05 } } ] } } ] })";
  std::string Why;
  const std::optional<EntityCatalogue> Catalogue =
      EntityCatalogue::Parse(Json, &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  CHECK_EQ(Catalogue->Find("town")->Buildings.WithoutUpkeep, 100);
  const BuildingSpec& Smith = Catalogue->Find("town")->Buildings.Buildings[0];
  CHECK_EQ(Smith.Inputs[kIron], 50);
  CHECK_EQ(Smith.PerMinute[kWeapons], 25);
  CHECK_EQ(Smith.Upkeep[kTools], 5);

  for (const char* Key : {"inputs", "upkeep"}) {
    std::string Bad = Json;
    const std::string Field = std::string("\"") + Key + "\": { \"";
    const std::size_t At = Bad.find(Field);
    REQUIRE_NE(At, std::string::npos);
    Bad.insert(At + Field.size(), "gold\": 1, \"");
    CHECK_FALSE(EntityCatalogue::Parse(Bad, &Why).has_value());
    CHECK_NE(Why.find("gold"), std::string::npos);
  }

  // a pace without upkeep is a percent, and optional
  for (const char* Pace : {"0", "50", "100"}) {
    std::string Paced = Json;
    Paced.insert(Paced.find("\"rings\""),
                 std::string("\"without_upkeep\": ") + Pace + ", ");
    const std::optional<EntityCatalogue> Read =
        EntityCatalogue::Parse(Paced, &Why);
    REQUIRE_MESSAGE(Read.has_value(), Why);
    CHECK_EQ(Read->Find("town")->Buildings.WithoutUpkeep, std::stoi(Pace));
  }
  for (const char* Pace : {"-1", "101", "\"half\""}) {
    CAPTURE(Pace);
    std::string Paced = Json;
    Paced.insert(Paced.find("\"rings\""),
                 std::string("\"without_upkeep\": ") + Pace + ", ");
    CHECK_FALSE(EntityCatalogue::Parse(Paced, &Why).has_value());
    CHECK_NE(Why.find("without_upkeep"), std::string::npos);
  }

  SpawnCityCommand Command("n", "", "e", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
                           {BiomeType::Plains}, 30, 2);
  Command.Resources = Catalogue->Resources();
  Command.Buildings = Catalogue->Find("town")->Buildings;
  std::vector<uint8_t> Wire;
  CommandCodec::Encode(QueuedCommand{1, 2, 0, Command}, &Wire);
  std::size_t Offset = 0;
  const std::optional<QueuedCommand> Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  CHECK_EQ(std::get<SpawnCityCommand>(Got->Command).Buildings.Buildings[0],
           Smith);
  CHECK_EQ(std::get<SpawnCityCommand>(Got->Command).Resources, TestGoods());
}

// ---------------------------------------------------------------- the UI

TEST_CASE("City management tab - the market window heads its columns, and "
          "shows each good's price, net and stock") {
  MarketTab World;
  World.Tab.ShowFor(std::string("Sargot"));
  MarketReport Report;
  Report.Goods = TestGoods();
  Report.Stock = Report.Supply = Report.Demand = Report.Prices = Rates();
  World.Tab.ShowResources(Report);
  const UiElement Box = World.Find("city_market_stock");
  float Right = 0.f;
  for (const char* Heading :
       {"heading_label", "heading_price", "heading_trend", "heading_stock"}) {
    const UiElement Cell = World.Find(std::string("city_market_") + Heading);
    CHECK_EQ(Cell.Parent, Box.Name);
    CHECK_GE(Cell.Left, Right);
    CHECK_LE(Cell.Left + Cell.Width, Box.Width);
    Right = Cell.Left + Cell.Width;
  }
  CHECK_EQ(World.Find("city_market_heading_price").Caption, "Price");
  // the net's heading is the button that sorts by it, after the trend's
  const UiElement Sort = World.Find("city_market_sort");
  CHECK_GE(Sort.Left, Box.Left + World.Find("city_market_heading_trend").Left);
  CHECK_LT(Sort.Left + Sort.Width, Box.Left + Box.Width);
  CHECK_EQ(World.Find("city_market_sort_text").Caption, "NET");
  CHECK_LT(World.Find("city_market_heading_label").Top,
           World.Find("city_market_0_label").Top);
  // supply and demand, in and out have gone from the table
  for (const char* Gone : {"city_market_heading", "city_market_heading_supply",
                           "city_market_heading_demand", "city_market_0",
                           "city_market_0_supply", "city_market_0_demand"}) {
    CHECK(Overlays().GetModel().Find(std::string(Gone) + "_" +
                                     std::to_string(World.Thread)) ==
          nullptr);
  }
  CHECK_EQ(World.Find("city_market_8_label").Caption, "Armour");

  Report.Stock[kTools] = 7;
  Report.Supply[kTools] = 240;
  Report.Demand[kTools] = 5;
  Report.Prices[kTools] = 75;
  World.Tab.ShowResources(Report);
  CHECK_EQ(World.Find("city_market_6_net").Caption, "+2.35");
  CHECK_EQ(World.Find("city_market_6_price").Caption, "75");
  CHECK_EQ(World.Find("city_market_6_stock").Caption, "7");
  CHECK_EQ(World.Find("city_market_0_net").Caption, "0");
}

TEST_CASE("City management tab - OVERVIEW opens a pie of where a good "
          "comes from, over the market window, kept up to date and closed "
          "with it") {
  MarketTab World;
  World.Tab.ShowFor(std::string("Sargot"));
  MarketReport Report;
  Report.Goods = TestGoods();
  Report.Stock = Report.Supply = Report.Demand = Report.Prices = Rates();
  Report.Supply[0] = 300;
  Report.Sources = {{"Brindle", Rates({{0, 1}})}};
  World.Tab.ShowResources(Report);
  CHECK_FALSE(World.Find("city_market_overview_0").Visible);
  World.Inbox.Enqueue(OpenCityMarketCommand{});
  World.Inbox.Dispatch();
  CHECK(World.Find("city_market_overview_0").Visible);
  CHECK_FALSE(World.Tab.OverviewOpen());
  CHECK_FALSE(World.Find("city_market_overview").Visible);

  World.Inbox.Enqueue(CityMarketOverviewPressedCommand{0});
  World.Inbox.Dispatch();
  REQUIRE(World.Tab.OverviewOpen());
  CHECK(World.Find("city_market_overview").Visible);
  CHECK_EQ(World.Find("city_market_overview_title").Caption,
           TestGoods()[0].Label);
  CHECK(World.Find("city_market_overview_pie").Visible);
  // over the market window
  CHECK_GT(World.Find("city_market_overview").Layer,
           World.Find("city_market_window").Layer);

  // a new report changes the pie without closing it
  Report.Supply[0] = 100;
  World.Tab.ShowResources(Report);
  CHECK(World.Tab.OverviewOpen());

  World.Inbox.Enqueue(CloseCityMarketOverviewCommand{});
  World.Inbox.Dispatch();
  CHECK_FALSE(World.Tab.OverviewOpen());
  CHECK(World.Tab.MarketOpen());
  // a line with no good, as when scrolled past the end, opens nothing
  World.Inbox.Enqueue(CityMarketOverviewPressedCommand{999});
  World.Inbox.Dispatch();
  CHECK_FALSE(World.Tab.OverviewOpen());
  // and closing the market closes it
  World.Inbox.Enqueue(CityMarketOverviewPressedCommand{0});
  World.Inbox.Enqueue(CloseCityMarketCommand{});
  World.Inbox.Dispatch();
  CHECK_FALSE(World.Tab.OverviewOpen());
  CHECK_FALSE(World.Find("city_market_overview").Visible);
}

TEST_CASE("City management tab - the market window is titled, and its "
          "goods are a table: a band behind the headings, a rule between "
          "columns and one under each line") {
  MarketTab World;
  World.Tab.ShowFor(std::string("Sargot"));
  MarketReport Report;
  Report.Goods = TestGoods();
  Report.Stock = Report.Supply = Report.Demand = Report.Prices = Rates();
  World.Tab.ShowResources(Report);
  World.Inbox.Enqueue(OpenCityMarketCommand{});
  World.Inbox.Dispatch();
  CHECK_EQ(World.Find("city_market_window_title").Caption, "Market");
  CHECK(World.Find("city_market_window_title").Visible);
  const UiElement Box = World.Find("city_market_stock");
  const UiElement Band = World.Find("city_market_rules_heading_band");
  const UiElement Heading = World.Find("city_market_heading_stock");
  CHECK(Band.Visible);
  CHECK_EQ(Band.Parent, Box.Name);
  CHECK_LE(Band.Top, Heading.Top);
  CHECK_GE(Band.Top + Band.Height, Heading.Top + Heading.Height);
  // a rule just left of each heading after the first, as tall as the lines
  for (int c = 1; c < 6; ++c) {
    const UiElement Rule =
        World.Find("city_market_rules_column_" + std::to_string(c));
    CHECK(Rule.Visible);
    CHECK_LE(Rule.Top + Rule.Height, Box.Height);
    CHECK_GT(Rule.Height, Box.Height * 0.5f);
  }
  CHECK_LT(World.Find("city_market_rules_column_4").Left, Heading.Left);
  CHECK_GT(World.Find("city_market_rules_column_4").Left,
           World.Find("city_market_heading_trend").Left);
  // the first line's rule between the headings and the first good
  const UiElement Under = World.Find("city_market_rules_row_0");
  CHECK_GE(Under.Top, Heading.Top + Heading.Height);
  CHECK_LE(Under.Top + Under.Height,
           World.Find("city_market_0_label").Top);

  World.Inbox.Enqueue(CloseCityMarketCommand{});
  World.Inbox.Dispatch();
  CHECK_FALSE(World.Find("city_market_rules_row_0").Visible);
  CHECK_FALSE(World.Find("city_market_rules_column_1").Visible);
  CHECK_FALSE(World.Find("city_market_window_title").Visible);
}

TEST_CASE("City management tab - the market scrolls goods past its box's "
          "bottom into view, by whole lines and parts of one, and no "
          "further than its last") {
  MarketTab World;
  World.Tab.ShowFor(std::string("Sargot"));
  MarketReport Report;
  for (int g = 0; g < 40; ++g) {
    Report.Goods.push_back({"g" + std::to_string(g), "Good " +
                            std::to_string(g), 10});
  }
  Report.Stock.assign(40, 0);
  for (int g = 0; g < 40; ++g) Report.Stock[g] = g;
  World.Tab.ShowResources(Report);
  // nothing open scrolls, so the camera zooms instead
  CHECK_FALSE(World.Tab.Scroll(-1.f));

  World.Inbox.Enqueue(OpenCityMarketCommand{});
  World.Inbox.Dispatch();
  const UiElement Box = World.Find("city_market_stock");
  // as many lines as fit inside the box, fewer than the goods
  std::size_t Fit = 0;
  const auto Line = [&World](std::size_t i) {
    return std::string("city_market_") + std::to_string(i) + "_label";
  };
  while (Overlays().GetModel().Find(Line(Fit) + "_" +
                                    std::to_string(World.Thread)) &&
         World.Find(Line(Fit)).Visible) {
    const UiElement Label = World.Find(Line(Fit));
    CHECK_LE(Label.Top + Label.Height, Box.Height);
    ++Fit;
  }
  REQUIRE_GT(Fit, 1u);
  REQUIRE_LT(Fit, 40u);
  CHECK_EQ(World.Find(Line(0)).Caption, "Good 0");

  // a bar down the box's left, its thumb the share of the goods shown
  const UiElement Bar = World.Find("city_market_scroll");
  CHECK(Bar.Visible);
  CHECK(World.Find("city_market_scroll_thumb").Visible);
  CHECK_LT(Bar.Left + Bar.Width, Box.Left);
  CHECK(Bar.Top == doctest::Approx(Box.Top));
  CHECK(Bar.Height == doctest::Approx(Box.Height));
  CHECK(World.Find("city_market_scroll_thumb").Top == doctest::Approx(0.f));
  CHECK(World.Find("city_market_scroll_thumb").Height ==
        doctest::Approx(Bar.Height * static_cast<float>(Fit) / 40.f));

  CHECK(World.Tab.Scroll(-1.f));
  CHECK_EQ(World.Find(Line(0)).Caption, "Good 1");
  // a shoulder held for part of a line moves nothing until it makes one
  World.Tab.Scroll(-0.6f);
  CHECK_EQ(World.Find(Line(0)).Caption, "Good 1");
  World.Tab.Scroll(-0.6f);
  CHECK_EQ(World.Find(Line(0)).Caption, "Good 2");

  const float Thumb = World.Find("city_market_scroll_thumb").Top;
  CHECK_GT(Thumb, 0.f);
  World.Tab.Scroll(-1000.f);
  CHECK_EQ(World.Find(Line(Fit - 1)).Caption, "Good 39");
  // the thumb at the track's bottom
  const UiElement AtEnd = World.Find("city_market_scroll_thumb");
  CHECK_GT(AtEnd.Top, Thumb);
  CHECK(AtEnd.Top + AtEnd.Height == doctest::Approx(Bar.Height));
  CHECK_EQ(World.Find(Line(0)).Caption, "Good " + std::to_string(40 - Fit));
  // and back up from the bottom at once, not from past it
  World.Tab.Scroll(1.f);
  CHECK_EQ(World.Find(Line(Fit - 1)).Caption, "Good 38");
  World.Tab.Scroll(1000.f);
  CHECK_EQ(World.Find(Line(0)).Caption, "Good 0");
  CHECK_EQ(World.Find(Line(Fit - 1)).Caption,
           "Good " + std::to_string(Fit - 1));

  // fewer goods than fit scroll back to the top and no further
  World.Tab.Scroll(-1000.f);
  Report.Goods = TestGoods();
  Report.Stock = Rates();
  World.Tab.ShowResources(Report);
  CHECK_EQ(World.Find(Line(0)).Caption, "Wood");
  World.Tab.Scroll(-3.f);
  CHECK_EQ(World.Find(Line(0)).Caption, "Wood");
  CHECK_FALSE(World.Find(Line(TestGoods().size())).Visible);
  // and the thumb fills the track
  CHECK(World.Find("city_market_scroll_thumb").Height ==
        doctest::Approx(Bar.Height));

  World.Inbox.Enqueue(CloseCityMarketCommand{});
  World.Inbox.Dispatch();
  CHECK_FALSE(World.Find("city_market_scroll").Visible);
  CHECK_FALSE(World.Find("city_market_scroll_thumb").Visible);
}

// ---------------------------------------------------- chips, sort, search

namespace {
// wood in surplus, iron and tools in want, stone in balance, the rest none
MarketReport NettedMarket() {
  MarketReport Report;
  Report.Goods = TestGoods();
  Report.Stock = Report.Prices = Rates();
  Report.Supply = Rates({{kWood, 300}, {kStone, 100}});
  Report.Demand = Rates({{kIron, 200}, {kTools, 50}, {kStone, 100}});
  return Report;
}

// the goods on the lines shown, top to bottom
std::vector<std::string> Listed(const MarketTab& World) {
  std::vector<std::string> Names;
  for (std::size_t i = 0;; ++i) {
    const std::string Name =
        "city_market_" + std::to_string(i) + "_label_" +
        std::to_string(World.Thread);
    const UiElement* Line = Overlays().GetModel().Find(Name);
    if (Line == nullptr || !Line->Visible) return Names;
    Names.push_back(Line->Caption);
  }
}

void Press(MarketTab* World, const auto& Command) {
  World->Inbox.Enqueue(Command);
  World->Inbox.Dispatch();
}
}  // namespace

TEST_CASE("City management tab - the market's chips say how many goods each "
          "filter lets through, and filter the goods") {
  MarketTab World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Tab.ShowResources(NettedMarket());
  Press(&World, OpenCityMarketCommand{});
  CHECK_EQ(World.Find("city_market_chip_0_text").Caption, "All 9");
  CHECK_EQ(World.Find("city_market_chip_1_text").Caption, "Short 2");
  CHECK_EQ(World.Find("city_market_chip_2_text").Caption, "Surplus 1");
  // the one in use is lit, and the chips are ahead of one another
  const UiStyle& Style = UiStyle::Game();
  CHECK_EQ(World.Find("city_market_chip_0").Material, Style.ChartColour(0));
  CHECK_EQ(World.Find("city_market_chip_1").Material, Style.ButtonColour);
  CHECK_LE(World.Find("city_market_chip_0").Left +
               World.Find("city_market_chip_0").Width,
           World.Find("city_market_chip_1").Left);
  CHECK_LE(World.Find("city_market_chip_1").Left +
               World.Find("city_market_chip_1").Width,
           World.Find("city_market_chip_2").Left);
  CHECK_EQ(Listed(World).size(), 9u);

  Press(&World, CityMarketFilterPressedCommand{MarketFilter::Short});
  CHECK(Listed(World) == std::vector<std::string>{"Iron", "Tools"});
  CHECK_EQ(World.Find("city_market_chip_1").Material, Style.ChartColour(0));
  CHECK_EQ(World.Find("city_market_chip_0").Material, Style.ButtonColour);
  Press(&World, CityMarketFilterPressedCommand{MarketFilter::Surplus});
  CHECK(Listed(World) == std::vector<std::string>{"Wood"});
  // a filter's lines are the overview's too
  Press(&World, CityMarketOverviewPressedCommand{0});
  CHECK_EQ(World.Find("city_market_overview_title").Caption, "Wood");
  Press(&World, CloseCityMarketOverviewCommand{});
  Press(&World, CityMarketFilterPressedCommand{MarketFilter::All});
  CHECK_EQ(Listed(World).size(), 9u);

  // the counts follow the market
  MarketReport Changed = NettedMarket();
  Changed.Demand[kMeat] = 500;
  World.Tab.ShowResources(Changed);
  CHECK_EQ(World.Find("city_market_chip_1_text").Caption, "Short 3");
  // and a closed window answers nothing
  Press(&World, CloseCityMarketCommand{});
  Press(&World, CityMarketFilterPressedCommand{MarketFilter::Short});
  CHECK_EQ(Listed(World).size(), 0u);
  Press(&World, OpenCityMarketCommand{});
  CHECK_EQ(Listed(World).size(), 9u);
}

TEST_CASE("City management tab - the market's NET heading sorts the goods by "
          "net, then the other way, then back") {
  MarketTab World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Tab.ShowResources(NettedMarket());
  Press(&World, OpenCityMarketCommand{});
  CHECK_EQ(Listed(World).front(), "Wood");

  Press(&World, CityMarketSortPressedCommand{});
  CHECK_EQ(World.Find("city_market_sort_text").Caption, "NET ^");
  CHECK_EQ(Listed(World).front(), "Iron");
  CHECK_EQ(Listed(World)[1], "Tools");
  CHECK_EQ(Listed(World).back(), "Wood");
  Press(&World, CityMarketSortPressedCommand{});
  CHECK_EQ(World.Find("city_market_sort_text").Caption, "NET v");
  CHECK_EQ(Listed(World).front(), "Wood");
  CHECK_EQ(Listed(World).back(), "Iron");
  Press(&World, CityMarketSortPressedCommand{});
  CHECK_EQ(World.Find("city_market_sort_text").Caption, "NET");
  CHECK_EQ(Listed(World)[1], "Stone");
  // each is a line that shows its own good's figures
  CHECK_EQ(World.Find("city_market_2_net").Caption, "-2");
}

TEST_CASE("City management tab - the market's search lists the goods with "
          "its words in their names, and the filter holds with it") {
  MarketTab World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Tab.ShowResources(NettedMarket());
  Press(&World, OpenCityMarketCommand{});
  Press(&World, CityMarketSearchCommand{"o"});
  // Wood, Stone, Iron, Tools, Bones, Weapons and Armour have an o, a letter
  // not in Meat or Fur
  CHECK_EQ(Listed(World).size(), 7u);
  Press(&World, CityMarketSearchCommand{"TOOL"});
  CHECK(Listed(World) == std::vector<std::string>{"Tools"});
  Press(&World, CityMarketFilterPressedCommand{MarketFilter::Surplus});
  CHECK(Listed(World).empty());
  Press(&World, CityMarketSearchCommand{""});
  CHECK(Listed(World) == std::vector<std::string>{"Wood"});
  // the counts are of the market, not of the search
  CHECK_EQ(World.Find("city_market_chip_0_text").Caption, "All 9");
}

TEST_CASE("City management tab - the market draws each good's price trend "
          "as a graph, drawn again as its prices change") {
  MarketTab World;
  World.Tab.ShowFor(std::string("Sargot"));
  MarketReport Report = NettedMarket();
  Report.Prices = Rates({{kWood, 10}});
  World.Tab.ShowResources(Report);
  Press(&World, OpenCityMarketCommand{});
  const auto Strips = [&World](const std::string& Line) {
    std::size_t Shown = 0;
    for (const std::string& Name : World.Find(Line).Children) {
      Shown += Overlays().GetModel().Find(Name)->Visible;
    }
    return Shown;
  };
  const UiElement Cell = World.Find("city_market_0_trend");
  CHECK_EQ(Cell.Parent, World.Find("city_market_stock").Name);
  CHECK(Cell.Visible);
  CHECK_GT(Strips("city_market_0_trend"), 0u);
  // in the colour of its net
  const std::string Name = World.Find("city_market_0_trend").Children.front();
  CHECK_EQ(Overlays().GetModel().Find(Name)->Material, SignColour(300));
  // inside the box, clear of its heading line
  CHECK_GE(Cell.Left, World.Find("city_market_heading_trend").Left);
  CHECK_LE(Cell.Left + Cell.Width,
           World.Find("city_market_heading_stock").Left);
  CHECK_GE(Cell.Top, World.Find("city_market_heading_trend").Top);

  Report.Prices = Rates({{kWood, 14}});
  World.Tab.ShowResources(Report);
  CHECK_GT(Strips("city_market_0_trend"), 0u);
  // only goods on a line draw a graph, and a closed window hides them
  Press(&World, CloseCityMarketCommand{});
  CHECK_FALSE(World.Find("city_market_0_trend").Visible);
}
