// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "core/EventBus.h"
#include "core/EventQueue.h"
#include "net/CommandCodec.h"
#include "render/RenderSystem.h"
#include "sim/CityJobs.h"
#include "sim/CityResources.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "ui/CityManagementTab.h"
#include "ui/OverlayController.h"

// a city's local economy: what its makers use up and its workers wear out,
// the supply and demand that comes of it, the prices those set, how a
// blueprint and the wire carry it, and the market window that shows it

namespace {
constexpr auto kWood = static_cast<std::size_t>(ResourceType::Wood);
constexpr auto kIron = static_cast<std::size_t>(ResourceType::Iron);
constexpr auto kFur = static_cast<std::size_t>(ResourceType::Fur);
constexpr auto kTools = static_cast<std::size_t>(ResourceType::Tools);
constexpr auto kWeapons = static_cast<std::size_t>(ResourceType::Weapons);
constexpr auto kArmour = static_cast<std::size_t>(ResourceType::Armour);
constexpr auto kSkilled = static_cast<std::size_t>(SocialClass::Skilled);
constexpr auto kUnskilled = static_cast<std::size_t>(SocialClass::Unskilled);
// a minute of 0.05 second ticks
constexpr int kTicksPerMinute = 1200;

JobSpec Job(const char* Name, SocialClass Class, int32_t Fixed) {
  JobSpec Spec;
  Spec.Name = Name;
  Spec.Label = Name;
  Spec.Class = Class;
  Spec.Fixed = Fixed;
  return Spec;
}

// 2 toolmakers, each making half a tool a minute from half a wood and half
// an iron
JobSpec Toolmakers() {
  JobSpec Maker = Job("toolmaker", SocialClass::Skilled, 2);
  Maker.Inputs[kWood] = 50;
  Maker.Inputs[kIron] = 50;
  Maker.PerMinute[kTools] = 50;
  return Maker;
}

// 2 lumberjacks, each cutting a wood a minute and wearing out half a tool
JobSpec Lumberjacks() {
  JobSpec Cutter = Job("lumberjack", SocialClass::Unskilled, 2);
  Cutter.PerMinute[kWood] = 100;
  Cutter.Upkeep[kTools] = 50;
  return Cutter;
}

// a placed city, so the state hash sees it, with 2 skilled and 2 unskilled
// heads working Jobs
entt::entity City(entt::registry* Registry, const std::vector<JobSpec>& Jobs) {
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Vec3::UnitY(), Vec3::UnitY());
  CityPopulationComponent People;
  People.Heads[kSkilled] = 2;
  People.Heads[kUnskilled] = 2;
  Registry->emplace<CityPopulationComponent>(Entity, People);
  Registry->emplace<CityStockComponent>(Entity);
  JobsSpec Spec;
  Spec.Jobs = Jobs;
  for (const JobSpec& Each : Jobs) Spec.Slots += Each.Fixed;
  Registry->emplace<CityJobsComponent>(Entity, StartingJobs(Spec, {}));
  return Entity;
}

void Work(entt::registry* Registry, int Ticks) {
  for (int i = 0; i < Ticks; ++i) {
    WorkJobs(Registry);
  }
}

const JobSpec* Named(const JobsSpec& Spec, const std::string& Name) {
  for (const JobSpec& Each : Spec.Jobs) {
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
  static int Next = 1130;
  return Next++;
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

TEST_CASE("Market - a price is its base when supply meets demand, and "
          "moves with demand over supply") {
  CHECK_EQ(MarketPrice(60, 200, 200, 0), 60);
  CHECK_EQ(MarketPrice(60, 100, 200, 0), 120);
  CHECK_EQ(MarketPrice(60, 200, 100, 0), 30);
  CHECK_EQ(MarketPrice(60, 300, 200, 0), 40);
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
          "minutes, and negatives count as none") {
  // 20 kept is 2 a minute, 200 hundredths
  CHECK_EQ(MarketPrice(60, 0, 200, 20), 60);
  CHECK_EQ(MarketPrice(60, 100, 200, 10), 60);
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
  CHECK_EQ(Stock.Prices[kWood], kResources[kWood].BasePrice * kPriceSwing);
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
  // supply meets demand, and the one tool kept is a tenth more offered
  CHECK_EQ(Stock.Prices[kTools], 60 * 100 / 110);
  // wood made twice as fast as it is wanted, with 11 kept, is cheap, iron
  // kept for 91 minutes as cheap as it gets, and fur, which nothing makes
  // or wants, stays at its base
  CHECK_EQ(Stock.Prices[kWood], 10 * 100 / (200 + 110));
  CHECK_EQ(Stock.Prices[kIron], kResources[kIron].BasePrice / kPriceSwing);
  CHECK_EQ(Stock.Prices[kFur], kResources[kFur].BasePrice);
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
  const JobsSpec& Spec = Game->Find("city")->Jobs;
  const JobSpec* Tools = Named(Spec, "toolmaker");
  const JobSpec* Weapons = Named(Spec, "weaponsmith");
  const JobSpec* Armour = Named(Spec, "armourer");
  REQUIRE(Tools != nullptr);
  REQUIRE(Weapons != nullptr);
  REQUIRE(Armour != nullptr);
  for (const JobSpec* Maker : {Tools, Weapons, Armour}) {
    CHECK_EQ(Maker->Class, SocialClass::Skilled);
    CHECK_GT(Maker->Inputs[kIron], 0);
  }
  CHECK_GT(Tools->Inputs[kWood], 0);
  CHECK_GT(Tools->PerMinute[kTools], 0);
  CHECK_EQ(Weapons->Inputs[kWood], 0);
  CHECK_GT(Weapons->PerMinute[kWeapons], 0);
  CHECK_GT(Armour->PerMinute[kArmour], 0);
  for (const JobSpec& Each : Spec.Jobs) {
    if (Each.Class == SocialClass::Unskilled) {
      CHECK_GT(Each.Upkeep[kTools], 0);
    }
    if (Each.Class == SocialClass::Garrison) {
      CHECK_GT(Each.Upkeep[kWeapons], 0);
    }
  }
  CHECK_GT(Named(Spec, "guard")->Upkeep[kArmour], 0);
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
  Registry.emplace<CityStockComponent>(Town);
  BiomeCounts Plains{};
  Plains[static_cast<std::size_t>(BiomeType::Plains)] = 19;
  Registry.emplace<CityJobsComponent>(Town,
                                      StartingJobs(Blueprint->Jobs, Plains));
  Work(&Registry, kTicksPerMinute);
  const CityStockComponent& Stock = Registry.get<CityStockComponent>(Town);
  for (const std::size_t Good : {kTools, kWeapons, kArmour, kIron}) {
    CHECK_GT(Stock.Demand[Good], 0);
  }
  for (std::size_t r = 0; r < kResourceCount; ++r) {
    const int32_t Base = kResources[r].BasePrice;
    CHECK_GE(Stock.Prices[r], Base / kPriceSwing);
    CHECK_LE(Stock.Prices[r], Base * kPriceSwing);
  }
}

TEST_CASE("Market - a blueprint's inputs and upkeep are read to the "
          "hundredth, refused for goods there are none of, and go over the "
          "wire") {
  const std::string Json = R"({ "destroy_label": "DES",
    "found_without_selection": [ "town" ],
    "blueprints": [ { "name": "town", "label": "TOWN", "archetype": "city",
      "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
      "units_per_minute": 0, "jobs": { "slots": 4, "rings": 0, "list": [
        { "name": "smith", "label": "Smith", "class": "skilled", "fixed": 2,
          "inputs": { "iron": 0.5 }, "per_minute": { "weapons": 0.25 },
          "upkeep": { "tools": 0.05 } } ] } } ] })";
  std::string Why;
  const std::optional<EntityCatalogue> Catalogue =
      EntityCatalogue::Parse(Json, &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  const JobSpec& Smith = Catalogue->Find("town")->Jobs.Jobs[0];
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

  SpawnCityCommand Command("n", "", "e", Vec3(0.f, 1.f, 0.f), Vec3::UnitY(),
                           {BiomeType::Plains}, 30, 2);
  Command.Jobs = Catalogue->Find("town")->Jobs;
  std::vector<uint8_t> Wire;
  CommandCodec::Encode(QueuedCommand{1, 2, 0, Command}, &Wire);
  std::size_t Offset = 0;
  const std::optional<QueuedCommand> Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  CHECK_EQ(std::get<SpawnCityCommand>(Got->Command).Jobs.Jobs[0], Smith);
}

// ---------------------------------------------------------------- the UI

TEST_CASE("City management tab - the market window heads its columns, and "
          "shows each good's stock, supply, demand and price") {
  MarketTab World;
  World.Tab.ShowFor(std::string("Sargot"));
  const UiElement Box = World.Find("city_market_stock");
  float Right = 0.f;
  for (const char* Heading :
       {"heading_label", "heading", "heading_supply", "heading_demand",
        "heading_price"}) {
    const UiElement Cell = World.Find(std::string("city_market_") + Heading);
    CHECK_EQ(Cell.Parent, Box.Name);
    CHECK_GE(Cell.Left, Right);
    CHECK_LE(Cell.Left + Cell.Width, Box.Width);
    Right = Cell.Left + Cell.Width;
  }
  CHECK_EQ(World.Find("city_market_heading_price").Caption, "Price");
  CHECK_LT(World.Find("city_market_heading").Top,
           World.Find("city_market_wood").Top);
  CHECK_EQ(World.Find("city_market_armour_label").Caption, "Armour");

  MarketReport Report;
  Report.Stock[kTools] = 7;
  Report.Supply[kTools] = 240;
  Report.Demand[kTools] = 5;
  Report.Prices[kTools] = 75;
  World.Tab.ShowResources(Report);
  CHECK_EQ(World.Find("city_market_tools").Caption, "7");
  CHECK_EQ(World.Find("city_market_tools_supply").Caption, "2.40");
  CHECK_EQ(World.Find("city_market_tools_demand").Caption, "0.05");
  CHECK_EQ(World.Find("city_market_tools_price").Caption, "75");
  CHECK_EQ(World.Find("city_market_wood_supply").Caption, "0.00");
}
