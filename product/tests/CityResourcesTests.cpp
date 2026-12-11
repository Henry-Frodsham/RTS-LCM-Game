// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <limits>
#include <numeric>
#include <optional>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "DetachedRenderQueue.h"
#include "TestGlobe.h"
#include "TestPlayerInbox.h"
#include "core/ErrorReporter.h"
#include "core/EventBus.h"
#include "core/EventQueue.h"
#include "input/ActionCommand.h"
#include "net/CommandCodec.h"
#include "render/RenderSystem.h"
#include "sim/CityResources.h"
#include "sim/ECSHelper.h"
#include "sim/EntityBlueprints.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "ui/CityManagementTab.h"
#include "ui/OverlayController.h"

// what a city's people gather from the land around it: how the land is
// counted, how the stock grows tick by tick, how a blueprint configures it,
// and the market window on the city's tab that shows it

namespace {
constexpr std::size_t kWood = static_cast<std::size_t>(ResourceType::Wood);
constexpr std::size_t kStone = static_cast<std::size_t>(ResourceType::Stone);
constexpr std::size_t kMeat = static_cast<std::size_t>(ResourceType::Meat);
constexpr std::size_t kFur = static_cast<std::size_t>(ResourceType::Fur);
constexpr std::size_t kForest = static_cast<std::size_t>(BiomeType::Forest);
constexpr auto kMountain = static_cast<std::size_t>(BiomeType::Mountain);
// a minute of 0.05 second ticks
constexpr int kTicksPerMinute = 1200;

// forest yields 60 wood and 30 meat a minute per 100 gatherers, mountain 60
// stone and 12 fur
GatheringSpec TestSpec() {
  GatheringSpec Spec;
  Spec.Rings = 1;
  Spec.Yields[kForest][kWood] = 60;
  Spec.Yields[kForest][kMeat] = 30;
  Spec.Yields[kMountain][kStone] = 60;
  Spec.Yields[kMountain][kFur] = 12;
  return Spec;
}

BiomeCounts Land(int32_t Forest, int32_t Mountain) {
  BiomeCounts Counts{};
  Counts[kForest] = Forest;
  Counts[kMountain] = Mountain;
  return Counts;
}

// a city of Unskilled and Garrison heads gathering as TestSpec says from
// Forest and Mountain tiles
entt::entity City(entt::registry* Registry, int32_t Unskilled,
                  int32_t Garrison, const BiomeCounts& Tiles) {
  // placed, as every city is, so the state hash sees it
  const entt::entity Entity = Registry->create();
  Registry->emplace<TransformComponent>(Entity, Vec3::UnitY(), Vec3::UnitY());
  CityPopulationComponent People;
  People.Heads[static_cast<std::size_t>(SocialClass::Unskilled)] = Unskilled;
  People.Heads[static_cast<std::size_t>(SocialClass::Garrison)] = Garrison;
  Registry->emplace<CityPopulationComponent>(Entity, People);
  Registry->emplace<CityStockComponent>(Entity,
                                        StartingStock(TestSpec(), Tiles));
  return Entity;
}

void Gather(entt::registry* Registry, int Ticks) {
  for (int i = 0; i < Ticks; ++i) {
    GatherResources(Registry);
  }
}

// a catalogue with one city gathering as Gathering (JSON) says, or the
// reason it was refused
std::optional<EntityCatalogue> CatalogueWith(const std::string& Gathering,
                                             std::string* Why,
                                             const char* Archetype = "city") {
  // a unit has no people, so is refused for gathering alone
  const std::string Stats =
      std::string(Archetype) == "city"
          ? R"("units_per_minute": 0, "population": { "start": 100,
      "seconds_per_person": 10, "mix": { "unskilled": 40, "skilled": 20,
      "noble": 5, "wealthy": 10, "garrison": 25 } })"
          : R"("health": 1, "range": 0, "power": 0, "speed": 1)";
  const std::string Json = R"({ "destroy_label": "DES",
    "found_without_selection": [ "town" ],
    "blueprints": [ { "name": "town", "label": "TOWN", "archetype": ")" +
                           std::string(Archetype) + R"(",
      "mesh": "city.gltf", "biomes": [ "Plains", "Forest", "Tundra",
      "Desert", "Mountain", "Ice", "Ocean" ],
      "pick_radius": 0.02, "pick_height": 0.03, )" + Stats +
                           Gathering + "} ] }";
  return EntityCatalogue::Parse(Json, Why);
}

std::string TestGathering() {
  return R"(, "gathering": { "rings": 1, "per_minute": {
      "Forest": { "wood": 60, "meat": 30 },
      "Mountain": { "stone": 60, "fur": 12 } } })";
}

std::string Refusal(const std::string& Gathering,
                    const char* Archetype = "city") {
  std::string Why;
  CHECK_FALSE(CatalogueWith(Gathering, &Why, Archetype).has_value());
  return Why;
}

// a simulation founding towns from the catalogue above, with player 1's
// inbox and no renderer, on the test globe or none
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
        CatalogueWith(TestGathering(), &Why);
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
  static int Next = 930;
  return Next++;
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

// ------------------------------------------------------------- gathering

TEST_CASE("Resources - 100 unskilled on land all forest bring in a minute's "
          "yield of wood in exactly a minute, and the garrison its meat") {
  entt::registry Registry;
  const entt::entity Town = City(&Registry, 100, 100, Land(7, 0));
  Gather(&Registry, kTicksPerMinute - 1);
  const ResourceCounts& Stock = Registry.get<CityStockComponent>(Town).Stock;
  CHECK_EQ(Stock[kWood], 59);
  CHECK_EQ(Stock[kMeat], 29);
  Gather(&Registry, 1);
  CHECK_EQ(Stock[kWood], 60);
  CHECK_EQ(Stock[kMeat], 30);
  // forest has no stone or fur in it
  CHECK_EQ(Stock[kStone], 0);
  CHECK_EQ(Stock[kFur], 0);
}

TEST_CASE("Resources - each resource is gathered only by its own class, in "
          "proportion to its heads") {
  entt::registry Registry;
  const entt::entity Woodsmen = City(&Registry, 50, 0, Land(1, 0));
  const entt::entity Hunters = City(&Registry, 0, 200, Land(1, 0));
  Gather(&Registry, kTicksPerMinute);
  const ResourceCounts& Wood = Registry.get<CityStockComponent>(Woodsmen).Stock;
  const ResourceCounts& Meat = Registry.get<CityStockComponent>(Hunters).Stock;
  CHECK_EQ(Wood[kWood], 30);
  CHECK_EQ(Wood[kMeat], 0);
  CHECK_EQ(Meat[kWood], 0);
  CHECK_EQ(Meat[kMeat], 60);
}

TEST_CASE("Resources - mixed land yields the average of its biomes, weighed "
          "by tiles") {
  entt::registry Registry;
  // a quarter forest, three quarters mountain
  const entt::entity Town = City(&Registry, 100, 100, Land(1, 3));
  Gather(&Registry, kTicksPerMinute * 4);
  const ResourceCounts& Stock = Registry.get<CityStockComponent>(Town).Stock;
  CHECK_EQ(Stock[kWood], 60);
  CHECK_EQ(Stock[kStone], 180);
  CHECK_EQ(Stock[kMeat], 30);
  CHECK_EQ(Stock[kFur], 36);
}

TEST_CASE("Resources - a city with no land, no gatherers, or land that "
          "yields nothing gathers nothing") {
  entt::registry Registry;
  const entt::entity Landless = City(&Registry, 100, 100, Land(0, 0));
  const entt::entity Empty = City(&Registry, 0, 0, Land(5, 5));
  BiomeCounts Ocean{};
  Ocean[static_cast<std::size_t>(BiomeType::Ocean)] = 7;
  const entt::entity Barren = City(&Registry, 100, 100, Ocean);
  Gather(&Registry, kTicksPerMinute * 3);
  for (const entt::entity Town : {Landless, Empty, Barren}) {
    CHECK_EQ(Registry.get<CityStockComponent>(Town).Stock, ResourceCounts{});
  }
  CHECK_EQ(Registry.get<CityStockComponent>(Landless).WorkPerUnit, 0);
}

TEST_CASE("Resources - negative land or yields count as none") {
  GatheringSpec Spec = TestSpec();
  Spec.Yields[kForest][kWood] = -60;
  const CityStockComponent City = StartingStock(Spec, Land(-3, 2));
  CHECK_EQ(City.Richness[kWood], 0);
  CHECK_EQ(City.Richness[kStone], 120);
  CHECK_EQ(City.WorkPerUnit, int64_t{2} * 100 * kTicksPerMinute);
}

TEST_CASE("Resources - a stock that can hold no more stays full") {
  entt::registry Registry;
  const entt::entity Town = City(&Registry, 100, 0, Land(1, 0));
  ResourceCounts& Stock = Registry.get<CityStockComponent>(Town).Stock;
  Stock[kWood] = std::numeric_limits<int32_t>::max() - 1;
  Gather(&Registry, kTicksPerMinute);
  CHECK_EQ(Stock[kWood], std::numeric_limits<int32_t>::max());
}

TEST_CASE("Resources - two simulations gather alike, and the state hash sees "
          "every unit and every tick towards the next") {
  entt::registry A;
  entt::registry B;
  City(&A, 40, 25, Land(4, 3));
  City(&B, 40, 25, Land(4, 3));
  const uint64_t Before = HashSimulation(A);
  CHECK_EQ(Before, HashSimulation(B));
  Gather(&A, 1);
  CHECK_NE(HashSimulation(A), Before);
  Gather(&A, 2999);
  Gather(&B, 3000);
  CHECK_EQ(HashSimulation(A), HashSimulation(B));
  CHECK_EQ(A.get<CityStockComponent>(A.view<CityStockComponent>().front())
               .Stock,
           B.get<CityStockComponent>(B.view<CityStockComponent>().front())
               .Stock);
}

// ------------------------------------------------------------ blueprints

TEST_CASE("Resources - a city founded on the globe gathers from the land "
          "around where it stands") {
  const Globe& World = TestGlobe();
  TownWorld Towns(&World);
  const Vec3 At = World.GetTile(0).GetCenter() * World.GetRadius();
  const entt::entity Town = Towns.Found(At);
  const CityStockComponent Expected =
      StartingStock(TestSpec(), LandAround(World, 0, 1));
  CHECK_EQ(Towns.Stock(Town).Richness, Expected.Richness);
  CHECK_EQ(Towns.Stock(Town).WorkPerUnit, Expected.WorkPerUnit);
  CHECK_GT(Towns.Stock(Town).WorkPerUnit, 0);
}

TEST_CASE("Resources - a city founded with no globe has no land") {
  TownWorld Towns;
  CHECK_EQ(Towns.Stock(Towns.Found(Vec3(0.f, 1.f, 0.f))).WorkPerUnit, 0);
}

TEST_CASE("Resources - the game's city gathers every resource somewhere, "
          "and a blueprint without gathering gathers nothing") {
  std::string Why;
  const std::optional<EntityCatalogue> Game =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Game.has_value(), Why);
  const GatheringSpec& Spec = Game->Find("city")->Gathering;
  CHECK_GT(Spec.Rings, 0);
  for (std::size_t r = 0; r < kResourceCount; ++r) {
    int32_t Best = 0;
    for (const ResourceCounts& Biome : Spec.Yields) {
      Best = std::max(Best, Biome[r]);
    }
    CHECK_MESSAGE(Best > 0, kResources[r].Key);
  }

  const std::optional<EntityCatalogue> Bare = CatalogueWith("", &Why);
  REQUIRE_MESSAGE(Bare.has_value(), Why);
  CHECK_EQ(Bare->Find("town")->Gathering.Rings, 0);
  CHECK_EQ(Bare->Find("town")->Gathering.Yields,
           GatheringSpec{}.Yields);
}

TEST_CASE("Resources - a blueprint's gathering is read by biome and "
          "resource") {
  std::string Why;
  const std::optional<EntityCatalogue> Catalogue =
      CatalogueWith(TestGathering(), &Why);
  REQUIRE_MESSAGE(Catalogue.has_value(), Why);
  const GatheringSpec& Spec = Catalogue->Find("town")->Gathering;
  CHECK_EQ(Spec.Rings, 1);
  CHECK_EQ(Spec.Yields, TestSpec().Yields);
}

TEST_CASE("Resources - a blueprint's gathering is refused when it can't be "
          "used") {
  const auto With = [](const std::string& Rings, const std::string& Yields) {
    return R"(, "gathering": { "rings": )" + Rings +
           R"(, "per_minute": )" + Yields + " }";
  };
  const std::string Fine = R"({ "Forest": { "wood": 10 } })";
  CHECK_NE(Refusal(R"(, "gathering": 3)").find("not an object"),
           std::string::npos);
  CHECK_NE(Refusal(R"(, "gathering": { "per_minute": {} })").find("rings"),
           std::string::npos);
  CHECK_NE(Refusal(With("-1", Fine)).find("\"rings\" is not 0 to 8"),
           std::string::npos);
  CHECK_NE(Refusal(With("9", Fine)).find("\"rings\" is not 0 to 8"),
           std::string::npos);
  CHECK_NE(Refusal(With("1", "[]")).find("per_minute"), std::string::npos);
  CHECK_NE(Refusal(With("1", R"({ "Swamp": { "wood": 1 } })")).find("Swamp"),
           std::string::npos);
  CHECK_NE(Refusal(With("1", R"({ "Forest": 5 })")).find("not an object"),
           std::string::npos);
  CHECK_NE(Refusal(With("1", R"({ "Forest": { "gold": 1 } })")).find("gold"),
           std::string::npos);
  CHECK_NE(Refusal(With("1", R"({ "Forest": { "wood": -1 } })"))
               .find("not 0 to 10000"),
           std::string::npos);
  CHECK_NE(Refusal(With("1", R"({ "Forest": { "wood": 10001 } })"))
               .find("not 0 to 10000"),
           std::string::npos);
  CHECK_NE(Refusal(With("1", R"({ "Forest": { "wood": "lots" } })"))
               .find("wrong type"),
           std::string::npos);
  CHECK_NE(Refusal(TestGathering(), "unit").find("only a city gathers"),
           std::string::npos);
}

TEST_CASE("Resources - a city's gathering goes over the wire with its "
          "command") {
  SpawnCityCommand City("n", "city.gltf", "e", Vec3(0.f, 1.f, 0.f),
                        Vec3::UnitY(), {BiomeType::Plains}, 30, 2);
  City.Gathering = TestSpec();
  std::vector<uint8_t> Wire;
  CommandCodec::Encode(QueuedCommand{1, 2, 0, City}, &Wire);
  size_t Offset = 0;
  const std::optional<QueuedCommand> Got = CommandCodec::Decode(Wire, &Offset);
  REQUIRE(Got.has_value());
  const GatheringSpec& Spec =
      std::get<SpawnCityCommand>(Got->Command).Gathering;
  CHECK_EQ(Spec.Rings, 1);
  CHECK_EQ(Spec.Yields, TestSpec().Yields);

  // gathering cut off on the wire is no command at all
  Wire.pop_back();
  Offset = 0;
  CHECK_FALSE(CommandCodec::Decode(Wire, &Offset).has_value());
}

// ------------------------------------------------- reporting to the player

TEST_CASE("Resources - the player is sent their selected city's stock, "
          "again only once it changes, and nothing with no city selected") {
  TownWorld Towns;
  const entt::entity Town = Towns.Found(Vec3(0.f, 1.f, 0.f));
  Towns.Factory.SendCityResources();
  CHECK(Towns.Inbox.TakeStocks().empty());

  Towns.Select(Town);
  Towns.Factory.SendCityResources();
  std::vector<ResourceCounts> Sent = Towns.Inbox.TakeStocks();
  REQUIRE_EQ(Sent.size(), 1);
  CHECK_EQ(Sent[0], ResourceCounts{});

  Towns.Factory.SendCityResources();
  CHECK(Towns.Inbox.TakeStocks().empty());

  Towns.Stock(Town).Stock[kStone] = 12;
  Towns.Factory.SendCityResources();
  Sent = Towns.Inbox.TakeStocks();
  REQUIRE_EQ(Sent.size(), 1);
  CHECK_EQ(Sent[0][kStone], 12);

  Towns.Factory.Apply(ClearSelectionCommand(1));
  Towns.Inbox.TakeSelectionResults();
  Towns.Stock(Town).Stock[kStone] = 13;
  Towns.Factory.SendCityResources();
  CHECK(Towns.Inbox.TakeStocks().empty());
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
  CHECK(Window.Left + Window.Width * 0.5f == doctest::Approx(0.5f));
  CHECK(Window.Top + Window.Height * 0.5f == doctest::Approx(0.5f));
  CHECK(Box.Visible);
  CHECK(Box.Bordered);
  CHECK_GT(Box.Left, Window.Left);
  CHECK_LT(Box.Left + Box.Width, Window.Left + Window.Width);
  CHECK_LT(Box.Top + Box.Height, Window.Top + Window.Height);
  const UiElement Close = World.Find("city_market_close");
  CHECK(Close.Visible);
  CHECK_LT(Close.Top + Close.Height, Box.Top);

  // a line for each resource, in order, inside the box
  float Above = 0.f;
  for (const ResourceInfo& Resource : kResources) {
    const UiElement Label =
        World.Find(std::string("city_market_") + Resource.Key + "_label");
    const UiElement Amount =
        World.Find(std::string("city_market_") + Resource.Key);
    CHECK(Label.Visible);
    CHECK_EQ(Label.Caption, Resource.Label);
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
  CHECK_FALSE(World.Find("city_market_wood").Visible);
  CHECK(World.Tab.IsOpen());
}

TEST_CASE("City management tab - the market shows the city's stock, kept "
          "up to date while closed") {
  MarketWorld World;
  World.Tab.ShowFor(std::string("Sargot"));
  World.Tab.ShowResources({12, 0, 3, 40, 7, 0});
  CHECK_EQ(World.Find("city_market_wood").Caption, "12");
  CHECK_EQ(World.Find("city_market_meat").Caption, "40");
  CHECK_EQ(World.Find("city_market_fur").Caption, "0");

  World.Press("city_tab_market");
  World.Tab.ShowResources({13, 1, 3, 40, 7, 2});
  CHECK_EQ(World.Find("city_market_wood").Caption, "13");
  CHECK_EQ(World.Find("city_market_fur").Caption, "2");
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
