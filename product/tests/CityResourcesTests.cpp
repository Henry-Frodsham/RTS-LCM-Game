// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <cstdint>
#include <numeric>
#include <optional>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "TestThreadIds.h"
#include "DetachedRenderQueue.h"
#include "TestGlobe.h"
#include "TestPlayerInbox.h"
#include "TestResources.h"
#include "engine/core/ErrorReporter.h"
#include "engine/core/EventBus.h"
#include "engine/core/EventQueue.h"
#include "engine/input/InputCommand.h"
#include "engine/render/RenderSystem.h"
#include "sim/Caravans.h"
#include "sim/CityComponents.h"
#include "sim/CityResources.h"
#include "sim/ECSHelper.h"
#include "sim/EntityBlueprints.h"
#include "sim/TransformComponent.h"
#include "sim/TraversalComponents.h"
#include "sim/WorldEvent.h"
#include "ui/CityManagementTab.h"
#include "engine/ui/OverlayController.h"
#include "ui/ScreenLayout.h"

// the goods a city keeps: how the catalogue lists them, how its land is
// counted, how its stock is sent to its player, and the market window on the
// city's tab that shows it

namespace {
// a catalogue with one city, its stock filled by the jobs that the jobs
// tests (CityBuildingsTests.cpp) cover
std::optional<EntityCatalogue> TownCatalogue(std::string* Why) {
  return EntityCatalogue::Parse(R"({ "destroy_label": "DES", )" +
                                    TestGoodsJson() + R"(
    "found_without_selection": [ "town" ],
    "blueprints": [ { "name": "town", "label": "TOWN", "archetype": "city",
      "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
      "units_per_minute": 0, "population": { "start": 100,
      "seconds_per_person": 10, "mix": { "peasants": 100 } } } ] })",
                                Why);
}

// a simulation founding towns from the catalogue above, with player 1's
// inbox and no renderer
struct TownWorld {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  ECSHelper Factory;
  TestPlayerInbox Inbox;

  explicit TownWorld(const Globe* World = nullptr)
      : Factory(&Registry, &Reporter, {&NoRenderer.Queue, World}) {
    std::string Why;
    const std::optional<EntityCatalogue> Catalogue = TownCatalogue(&Why);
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

  CityStockComponent& Stock(entt::entity Town) {
    return Registry.get<CityStockComponent>(Town);
  }

  void Select(entt::entity Entity) {
    const Vec3 Above =
        Registry.get<TransformComponent>(Entity).Position + Vec3::UnitY();
    Factory.Apply(
        SelectAtCursorCommand(1, SimRay(Above, -Vec3::UnitY()), false));
    Inbox.TakeSelectionResults();
  }
};

// TestGoods with Prices, and no stock, supply or demand
MarketReport Priced(const ResourceCounts& Prices) {
  return {TestGoods(), Rates(), Rates(), Rates(), Prices, Rates(), Rates()};
}

// TestGoods with Stock of each, and no supply, demand or prices
MarketReport Report(const ResourceCounts& Stock) {
  return {TestGoods(), Stock, Rates(), Rates(), Rates(), Rates(), Rates()};
}

// the reason a catalogue with Resources (a "resources" entry, with its
// comma) and no blueprints is refused
std::string ResourcesRefusal(const std::string& Resources) {
  std::string Why;
  CHECK_FALSE(EntityCatalogue::Parse(R"({ "destroy_label": "DES", )" +
                                         Resources + R"("blueprints": [] })",
                                     &Why)
                  .has_value());
  return Why;
}

int32_t Sum(const BiomeCounts& Counts) {
  return std::accumulate(Counts.begin(), Counts.end(), int32_t{0});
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

// a tab wired to an instance's inbox as GameInstance wires it, its buttons
// pressed as the main thread presses them
struct MarketWorld {
  int Thread = NextThreadNumber();
  EventBus Bus;
  EventQueue Inbox{&Bus};
  CityManagementTab Tab{Thread};

  MarketWorld() { Tab.Listen(Bus, &Inbox, nullptr); }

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
}  // namespace

// ------------------------------------------------------------- the goods

TEST_CASE("Resources - the catalogue's goods are read in order, and none "
          "without a \"resources\" list") {
  std::string Why;
  const std::optional<EntityCatalogue> Catalogue = TownCatalogue(&Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  CHECK_EQ(Catalogue->Resources(), TestGoods());
  CHECK_EQ(FindResource(Catalogue->Resources(), "iron"), kIron);
  CHECK_EQ(FindResource(Catalogue->Resources(), "armour"), kArmour);
  CHECK_FALSE(FindResource(Catalogue->Resources(), "gold").has_value());
  CHECK_FALSE(FindResource({}, "wood").has_value());

  const std::optional<EntityCatalogue> Bare = EntityCatalogue::Parse(
      R"({ "destroy_label": "DES", "blueprints": [] })", &Why);
  REQUIRE_MESSAGE(Bare.has_value(), Why);
  CHECK(Bare->Resources().empty());
}

TEST_CASE("Resources - the game lists its goods in its blueprints, each "
          "with a label and a price") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  REQUIRE_FALSE(Game->Resources().empty());
  for (const char* Key : {"wood", "stone", "iron", "meat", "bones", "fur",
                          "tools", "weapons", "armour"}) {
    CHECK_MESSAGE(FindResource(Game->Resources(), Key).has_value(), Key);
  }
  // every job's rates are kept for every good, whether it names it or not
  for (const BuildingSpec& Building : Game->Find("city")->Buildings.Buildings) {
    CHECK_EQ(Building.PerMinute.size(), Game->Resources().size());
    CHECK_EQ(Building.Inputs.size(), Game->Resources().size());
    CHECK_EQ(Building.Upkeep.size(), Game->Resources().size());
  }
}

TEST_CASE("Resources - goods are refused when they can't be used") {
  const auto Good = [](const std::string& Fields) {
    return R"("resources": [ { )" + Fields + " } ], ";
  };
  CHECK_NE(ResourcesRefusal(R"("resources": 3, )").find("not a list"),
           std::string::npos);
  CHECK_NE(ResourcesRefusal(R"("resources": [ 3 ], )").find("not an object"),
           std::string::npos);
  CHECK_NE(ResourcesRefusal(Good(R"("label": "Gold", "base_price": 5)"))
               .find("\"key\""),
           std::string::npos);
  CHECK_NE(ResourcesRefusal(Good(R"("key": "gold", "base_price": 5)"))
               .find("\"label\""),
           std::string::npos);
  CHECK_NE(ResourcesRefusal(Good(R"("key": "gold", "label": "Gold")"))
               .find("\"base_price\""),
           std::string::npos);
  CHECK_NE(ResourcesRefusal(
               Good(R"("key": "", "label": "Gold", "base_price": 5)"))
               .find("empty"),
           std::string::npos);
  CHECK_NE(ResourcesRefusal(
               Good(R"("key": "gold", "label": "", "base_price": 5)"))
               .find("empty"),
           std::string::npos);
  CHECK_NE(ResourcesRefusal(
               Good(R"("key": "gold", "label": "Gold", "base_price": "5")"))
               .find("wrong type"),
           std::string::npos);
  for (const char* Price : {"0", "-3", "1000001"}) {
    CAPTURE(Price);
    CHECK_NE(ResourcesRefusal(Good(R"("key": "gold", "label": "Gold", )"
                                   R"("base_price": )" +
                                   std::string(Price)))
                 .find("1 to 1000000"),
             std::string::npos);
  }
  CHECK_NE(ResourcesRefusal(R"("resources": [
      { "key": "gold", "label": "Gold", "base_price": 5 },
      { "key": "gold", "label": "Fool's gold", "base_price": 1 } ], )")
               .find("two resources are called \"gold\""),
           std::string::npos);

  // the cheapest and dearest goods allowed are fine
  std::string Why;
  CHECK_MESSAGE(EntityCatalogue::Parse(R"({ "destroy_label": "DES",
      "resources": [ { "key": "a", "label": "A", "base_price": 1 },
        { "key": "b", "label": "B", "base_price": 1000000 } ],
      "blueprints": [] })",
                                       &Why)
                    .has_value(),
                Why);
}

TEST_CASE("Resources - a stock starts with none of each of its goods, "
          "each priced at its base") {
  const CityStockComponent Stock = StartingStock(TestGoods());
  CHECK_EQ(Stock.Goods, TestGoods());
  for (const ResourceCounts* Counts :
       {&Stock.Stock, &Stock.Supply, &Stock.Demand}) {
    CHECK_EQ(*Counts, Rates());
  }
  for (std::size_t r = 0; r < TestGoods().size(); ++r) {
    CHECK_EQ(Stock.Prices[r], TestGoods()[r].BasePrice);
  }
  CHECK_EQ(Stock.Progress, std::vector<int64_t>(TestGoods().size(), 0));
  CHECK_EQ(Stock.Used, std::vector<int64_t>(TestGoods().size(), 0));

  const CityStockComponent None = StartingStock({});
  CHECK(None.Goods.empty());
  CHECK(None.Stock.empty());
  CHECK(None.Used.empty());
}

TEST_CASE("Resources - a city founded from the catalogue keeps a stock of "
          "every one of its goods") {
  TownWorld Towns;
  const entt::entity Town = Towns.Found(Vec3(0.f, 1.f, 0.f));
  CHECK_EQ(Towns.Stock(Town).Goods, TestGoods());
  CHECK_EQ(Towns.Stock(Town).Stock, Rates());
}

// ------------------------------------------------------------------ land

TEST_CASE("Resources - a city's land is its own tile, then each ring of "
          "neighbours out from it, counted by biome") {
  const Globe& World = TestGlobe();
  const uint32_t Home = 0;
  const BiomeCounts Own = LandAround(World, Home, 0);
  CHECK_EQ(Sum(Own), 1);
  CHECK_EQ(Own[static_cast<std::size_t>(World.GetTile(Home).GetBiome())], 1);

  const int32_t Neighbours = World.GetTile(Home).GetNeighborCount();
  CHECK_EQ(Sum(LandAround(World, Home, 1)), 1 + Neighbours);
  // each ring is wider than the one inside it, and no tile counts twice
  const int32_t Two = Sum(LandAround(World, Home, 2));
  CHECK_GT(Two, 1 + 2 * Neighbours);
  CHECK_LE(Two, 1 + Neighbours + Neighbours * Neighbours);
}

TEST_CASE("Resources - no tile, or a tile off the globe, is no land") {
  CHECK_EQ(Sum(LandAround(TestGlobe(), InvalidTileID, 2)), 0);
  CHECK_EQ(Sum(LandAround(TestGlobe(), TestGlobe().GetTileCount(), 2)), 0);
}

// ------------------------------------------------- reporting to the player

TEST_CASE("Resources - the player is sent their selected city's stock, "
          "again only once it changes, and nothing with no city selected") {
  TownWorld Towns;
  const entt::entity Town = Towns.Found(Vec3(0.f, 1.f, 0.f));
  Towns.Factory.SendCityResources();
  CHECK(Towns.Inbox.TakeMarkets().empty());

  Towns.Select(Town);
  Towns.Factory.SendCityResources();
  std::vector<MarketReport> Sent = Towns.Inbox.TakeMarkets();
  REQUIRE_EQ(Sent.size(), 1);
  // a new city's goods are at their base prices
  MarketReport New = Report(Rates());
  for (std::size_t r = 0; r < TestGoods().size(); ++r) {
    New.Prices[r] = TestGoods()[r].BasePrice;
  }
  CHECK_EQ(Sent[0], New);

  Towns.Factory.SendCityResources();
  CHECK(Towns.Inbox.TakeMarkets().empty());

  Towns.Stock(Town).Stock[kStone] = 12;
  Towns.Factory.SendCityResources();
  Sent = Towns.Inbox.TakeMarkets();
  REQUIRE_EQ(Sent.size(), 1);
  CHECK_EQ(Sent[0].Stock[kStone], 12);

  Towns.Factory.Apply(ClearSelectionCommand(1));
  Towns.Inbox.TakeSelectionResults();
  Towns.Stock(Town).Stock[kStone] = 13;
  Towns.Factory.SendCityResources();
  CHECK(Towns.Inbox.TakeMarkets().empty());
}

// --------------------------------------------------------------- market

TEST_CASE("City management tab - a MARKET button sits at the right of the "
          "actions box, beside PROJECTS, and shows with the tab") {
  MarketWorld World;
  CHECK_FALSE(World.Find("city_tab_market").Visible);

  World.Tab.ShowFor(std::string("Sargot"));
  const UiElement Actions = World.Find("city_tab_actions");
  const UiElement Projects = World.Find("city_tab_projects");
  const UiElement Market = World.Find("city_tab_market");
  CHECK(Market.Visible);
  CHECK_GT(Market.Top, Actions.Top);
  CHECK_LT(Market.Top + Market.Height, Actions.Top + Actions.Height);
  CHECK_GT(Market.Left, Projects.Left + Projects.Width);
  CHECK_LT(Market.Left + Market.Width, Actions.Left + Actions.Width);
  CHECK_LT(Actions.Left + Actions.Width - (Market.Left + Market.Width),
           0.02f);
  REQUIRE_FALSE(Market.Children.empty());
  CHECK_EQ(Overlays().GetModel().Find(Market.Children[0])->Caption, "MARKET");

  World.Tab.ShowFor(std::nullopt);
  CHECK_FALSE(World.Find("city_tab_market").Visible);
}

TEST_CASE("City management tab - MARKET opens a window in the middle of the "
          "screen listing every resource, and its X closes it") {
  MarketWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  CHECK_FALSE(World.Tab.MarketOpen());
  CHECK_FALSE(World.Find("city_market_window").Visible);
  CHECK_FALSE(World.Find("city_market_stock").Visible);

  World.Press("city_tab_market");
  CHECK(World.Tab.MarketOpen());
  const UiElement Window = World.Find("city_market_window");
  const UiElement Box = World.Find("city_market_stock");
  CHECK(Window.Visible);
  CHECK(Window.Left + Window.Width * 0.5f ==
        doctest::Approx(kWindowsCentreX));
  CHECK(Window.Top + Window.Height * 0.5f == doctest::Approx(0.5f));
  CHECK(Box.Visible);
  CHECK(Box.Bordered);
  CHECK_GT(Box.Left, Window.Left);
  CHECK_LT(Box.Left + Box.Width, Window.Left + Window.Width);
  CHECK_LT(Box.Top + Box.Height, Window.Top + Window.Height);
  const UiElement Close = World.Find("city_market_close");
  CHECK(Close.Visible);
  CHECK_LT(Close.Top + Close.Height, Box.Top);

  // no lines until a report says which goods there are
  CHECK(Overlays().GetModel().Find("city_market_0_" +
                                   std::to_string(World.Thread)) == nullptr);
  World.Tab.ShowResources(Report(Rates()));

  // a line for each good, in order, inside the box
  float Above = 0.f;
  for (std::size_t i = 0; i < TestGoods().size(); ++i) {
    const std::string Line = "city_market_" + std::to_string(i);
    const UiElement Label = World.Find(Line + "_label");
    const UiElement Amount = World.Find(Line + "_price");
    CHECK(Label.Visible);
    CHECK_EQ(Label.Caption, TestGoods()[i].Label);
    CHECK_EQ(Label.Parent, Box.Name);
    CHECK_EQ(Amount.Parent, Box.Name);
    CHECK_GE(Label.Top, Above);
    CHECK(Amount.Top == doctest::Approx(Label.Top));
    CHECK_LE(Label.Left + Label.Width, Amount.Left);
    CHECK_LE(Amount.Left + Amount.Width, Box.Width);
    CHECK_LE(Amount.Top + Amount.Height, Box.Height);
    Above = Label.Top + Label.Height;
  }

  World.Press("city_market_close");
  CHECK_FALSE(World.Tab.MarketOpen());
  CHECK_FALSE(World.Find("city_market_window").Visible);
  CHECK_FALSE(World.Find("city_market_0_label").Visible);
  CHECK(World.Tab.IsOpen());
}

TEST_CASE("City management tab - the market shows the city's prices, kept "
          "up to date while closed") {
  MarketWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Tab.ShowResources(
      Priced(Rates({{kWood, 12}, {kIron, 3}, {kMeat, 40}, {kBones, 7}})));
  CHECK_EQ(World.Find("city_market_0_price").Caption, "12");
  CHECK_EQ(World.Find("city_market_3_price").Caption, "40");
  CHECK_EQ(World.Find("city_market_5_price").Caption, "0");

  World.Press("city_tab_market");
  World.Tab.ShowResources(Priced(Rates(
      {{kWood, 13}, {kStone, 1}, {kIron, 3}, {kMeat, 40}, {kBones, 7},
       {kFur, 2}})));
  CHECK_EQ(World.Find("city_market_0_price").Caption, "13");
  CHECK_EQ(World.Find("city_market_5_price").Caption, "2");
}

TEST_CASE("City management tab - the market shows only the goods its last "
          "report names") {
  MarketWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Press("city_tab_market");
  World.Tab.ShowResources(Report(Rates()));
  REQUIRE(World.Find("city_market_8_label").Visible);

  MarketReport Fewer;
  Fewer.Goods = {TestGoods()[kWood], TestGoods()[kStone]};
  Fewer.Prices = {5, 6};
  World.Tab.ShowResources(Fewer);
  CHECK(World.Find("city_market_0_label").Visible);
  CHECK_EQ(World.Find("city_market_1_price").Caption, "6");
  CHECK_FALSE(World.Find("city_market_2_label").Visible);
  CHECK_FALSE(World.Find("city_market_8_label").Visible);
  // counts shorter than the goods show as none
  CHECK_EQ(World.Find("city_market_0_stock").Caption, "0");

  World.Tab.ShowResources(MarketReport{});
  CHECK_FALSE(World.Find("city_market_0_label").Visible);

  // lines come back with the goods, but not while the window is closed
  World.Press("city_market_close");
  World.Tab.ShowResources(Report(Rates()));
  CHECK_FALSE(World.Find("city_market_8_label").Visible);
  World.Press("city_tab_market");
  CHECK(World.Find("city_market_8_label").Visible);
}

TEST_CASE("City management tab - the market and projects windows are never "
          "open together") {
  MarketWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Press("city_tab_projects");
  REQUIRE(World.Tab.ProjectsOpen());

  World.Press("city_tab_market");
  CHECK(World.Tab.MarketOpen());
  CHECK_FALSE(World.Tab.ProjectsOpen());

  World.Press("city_tab_projects");
  CHECK(World.Tab.ProjectsOpen());
  CHECK_FALSE(World.Tab.MarketOpen());
  CHECK_FALSE(World.Find("city_market_stock").Visible);
}

TEST_CASE("City management tab - the market closes with the tab, and can't "
          "be opened without it") {
  MarketWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Press("city_tab_market");
  REQUIRE(World.Tab.MarketOpen());

  World.Tab.ShowFor(std::nullopt);
  CHECK_FALSE(World.Tab.MarketOpen());
  CHECK_FALSE(World.Find("city_market_window").Visible);
  CHECK_FALSE(World.Find("city_market_stock").Visible);

  // a press already on its way when the tab closed opens nothing
  World.Inbox.Enqueue(OpenCityMarketCommand{});
  World.Inbox.Dispatch();
  CHECK_FALSE(World.Tab.MarketOpen());
}

// ------------------------------------------------------------ caravans

namespace {
// a caravan of player Owner's, from Home, Leg of its trip to Market (out to
// it, or back from it), carrying Cargo of Good
entt::entity PlaceCaravan(TownWorld* Towns, int Owner, entt::entity Home,
                          CaravanLeg Leg, entt::entity Market, int32_t Good,
                          int32_t Cargo) {
  const entt::entity Entity = Towns->Registry.create();
  Towns->Registry.emplace<OwnershipComponent>(Entity, Owner);
  Towns->Registry.emplace<TransformComponent>(Entity, Vec3(1.f, 0.f, 0.f),
                                              Vec3::UnitX());
  CaravanComponent Caravan;
  Caravan.Home = Home;
  Caravan.Leg = Leg;
  Caravan.Market = Market;
  // bought at home going out, and at its market going home
  Caravan.Source = Leg == CaravanLeg::Out ? Home : Market;
  Caravan.Good = Good;
  Caravan.Cargo = Cargo;
  Towns->Registry.emplace<CaravanComponent>(Entity, Caravan);
  return Entity;
}
}  // namespace

TEST_CASE("Resources - the market sent counts what caravans are bringing "
          "in and carrying out") {
  TownWorld Towns;
  const entt::entity Town = Towns.Found(Vec3(0.f, 1.f, 0.f));
  const entt::entity Other = Towns.Found(Vec3(0.f, -1.f, 0.f));
  Towns.Stock(Town).Inbound[kStone] = 7;
  // bought here on the way out, and bought here on the way back home
  PlaceCaravan(&Towns, 1, Town, CaravanLeg::Out, Other, kIron, 4);
  PlaceCaravan(&Towns, 1, Other, CaravanLeg::Back, Town, kWood, 3);
  // waiting at home, carrying nothing out
  PlaceCaravan(&Towns, 1, Town, CaravanLeg::Home, entt::null, kMeat, 9);
  Towns.Select(Town);
  Towns.Factory.SendCityResources();
  const std::vector<MarketReport> Sent = Towns.Inbox.TakeMarkets();
  REQUIRE_EQ(Sent.size(), 1);
  CHECK_EQ(Sent[0].Imports, Rates({{kStone, 7}}));
  CHECK_EQ(Sent[0].Exports, Rates({{kIron, 4}, {kWood, 3}}));
}

TEST_CASE("Resources - the player is sent their first selected caravan of "
          "their own, again only once it changes, and then none") {
  TownWorld Towns;
  const entt::entity Town = Towns.Found(Vec3(0.f, 1.f, 0.f));
  Towns.Registry.get<CityNameComponent>(Town).Name = "Ashford";
  Towns.Factory.SendCaravans();
  // none selected: the panel starts hidden, so none is news once
  std::vector<std::optional<CaravanReport>> Sent = Towns.Inbox.TakeCaravans();
  REQUIRE_EQ(Sent.size(), 1);
  CHECK_FALSE(Sent[0].has_value());

  const entt::entity Later =
      PlaceCaravan(&Towns, 1, Town, CaravanLeg::Home, entt::null, kNoGood, 0);
  const entt::entity First =
      PlaceCaravan(&Towns, 1, Town, CaravanLeg::Home, entt::null, kNoGood, 0);
  const entt::entity Theirs =
      PlaceCaravan(&Towns, 2, Town, CaravanLeg::Home, entt::null, kNoGood, 0);
  Towns.Registry.emplace<SelectedComponent>(Theirs, 1, 0u);
  Towns.Registry.emplace<SelectedComponent>(Later, 1, 5u);
  Towns.Registry.emplace<SelectedComponent>(First, 1, 2u);
  Towns.Registry.get<CaravanComponent>(First).Cargo = 6;
  Towns.Factory.SendCaravans();
  Sent = Towns.Inbox.TakeCaravans();
  REQUIRE_EQ(Sent.size(), 1);
  REQUIRE(Sent[0].has_value());
  CHECK_EQ(Sent[0]->Home, "Ashford");
  CHECK_EQ(Sent[0]->Cargo, 6);

  Towns.Factory.SendCaravans();
  CHECK(Towns.Inbox.TakeCaravans().empty());

  Towns.Registry.remove<SelectedComponent>(First);
  Towns.Registry.remove<SelectedComponent>(Later);
  Towns.Factory.SendCaravans();
  Sent = Towns.Inbox.TakeCaravans();
  REQUIRE_EQ(Sent.size(), 1);
  CHECK_FALSE(Sent[0].has_value());
}

TEST_CASE("Resources - a caravan can't be ordered to move or preview a "
          "path: it goes where its trade takes it") {
  TownWorld Towns(&TestGlobe());
  const Globe& G = TestGlobe();
  uint32_t Plains = 0;
  while (G.GetTile(Plains).GetBiome() != BiomeType::Plains) ++Plains;
  const uint32_t Goal = G.GetTile(Plains).GetNeighbor(0);
  const auto Walker = [&](bool Trades) {
    const entt::entity Entity = Towns.Registry.create();
    Towns.Registry.emplace<OwnershipComponent>(Entity, 1);
    Towns.Registry.emplace<TransformComponent>(
        Entity, G.GetTileSurfacePosition(Plains),
        G.GetTileSurfaceNormal(Plains));
    Towns.Registry.emplace<MovableComponent>(
        Entity,
        std::vector<BiomeType>{BiomeType::Plains, G.GetTile(Goal).GetBiome()},
        1.f);
    if (Trades) Towns.Registry.emplace<CaravanComponent>(Entity);
    Towns.Factory.Apply(MoveUnitCommand(Entity, G.GetTileSurfacePosition(Goal),
                                        G.GetTileSurfaceNormal(Goal),
                                        G.GetTile(Goal).GetBiome(), 1));
    Towns.Factory.Apply(PreviewPathCommand(Entity,
                                           G.GetTileSurfacePosition(Goal),
                                           G.GetTile(Goal).GetBiome(), 1));
    return Entity;
  };
  const entt::entity Unit = Walker(false);
  const entt::entity Caravan = Walker(true);
  CHECK(Towns.Registry.all_of<PathRequestComponent>(Unit));
  CHECK(Towns.Registry.all_of<PathPreviewRequestComponent>(Unit));
  CHECK_FALSE(Towns.Registry.all_of<PathRequestComponent>(Caravan));
  CHECK_FALSE(Towns.Registry.all_of<PathPreviewRequestComponent>(Caravan));
}
