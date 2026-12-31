// Copyright (c) 2026 Henry Frodsham
#include <doctest/doctest.h>

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <deque>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <entt/entt.hpp>

#include "DetachedRenderQueue.h"
#include "TestGlobe.h"
#include "TestResources.h"
#include "engine/core/ErrorReporter.h"
#include "sim/Caravans.h"
#include "sim/CityBuildings.h"
#include "sim/CityComponents.h"
#include "sim/CityHousing.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/ECSHelper.h"
#include "sim/EntityBlueprints.h"
#include "sim/Pathfinder.h"
#include "sim/Roads.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/TraversalComponents.h"
#include "sim/Treasury.h"
#include "sim/UnitRenderEvent.h"
#include "sim/WorldManager.h"

// roads: tiles a city's construction lays, which make whatever walks them
// quicker, and the command, blueprint and line that ask for them

namespace {
constexpr int32_t kPlayer = 1;

std::vector<BiomeType> Land() {
  return {BiomeType::Desert, BiomeType::Forest, BiomeType::Plains,
          BiomeType::Tundra, BiomeType::Ice};
}

// each tile takes 2 points and a stone, or 10 coins with no builders
RoadSpec TestRoad() { return {2, 10, "stone", 1, Land()}; }

struct Route {
  uint32_t From = InvalidTileID;
  uint32_t To = InvalidTileID;
  std::vector<uint32_t> Path;
};

// two land tiles at least Least steps apart by road, and the way between
Route FindRoute(const Globe& G, std::size_t Least = 3) {
  Pathfinder::RegionCache Regions;
  const BiomeMask Mask = BiomeMaskOf(Land());
  for (uint32_t From = 0; From < G.GetTileCount(); ++From) {
    if (!MaskAllows(Mask, G.GetTile(From).GetBiome())) continue;
    for (uint32_t To = From + 1; To < G.GetTileCount(); ++To) {
      if (!MaskAllows(Mask, G.GetTile(To).GetBiome())) continue;
      std::vector<uint32_t> Path =
          PlanRoad(G, &Regions, nullptr, Mask, From, To);
      if (Path.size() >= Least) return {From, To, std::move(Path)};
    }
  }
  return {};
}

// a city with Stone stone that can lay TestRoad
struct RoadCity {
  entt::registry Registry;
  entt::entity City = entt::null;

  explicit RoadCity(int32_t Stone = 100) {
    City = Registry.create();
    CityStockComponent Stock = StartingStock(TestGoods());
    Stock.Stock[kStone] = Stone;
    Registry.emplace<CityStockComponent>(City, std::move(Stock));
    Registry.emplace<CityBuildingsComponent>(
        City, StartingBuildings(BuildingsSpec{}, {}));
    Registry.emplace<CityProjectsComponent>(City);
    Registry.emplace<CityRoadsComponent>(City).Spec = TestRoad();
  }
  CityRoadsComponent& Roads() { return Registry.get<CityRoadsComponent>(City); }
  CityBuildingsComponent& Buildings() {
    return Registry.get<CityBuildingsComponent>(City);
  }
  CityStockComponent& Stock() { return Registry.get<CityStockComponent>(City); }
  CityProjectsComponent& Projects() {
    return Registry.get<CityProjectsComponent>(City);
  }
  void Order(const Route& Way, int64_t Ticket = 0) {
    RoadOrder Order;
    Order.Ticket = Ticket;
    Order.From = Way.From;
    Order.Path = Way.Path;
    Roads().Orders.push_back(std::move(Order));
  }
  // Points of construction done since the city last took them
  std::vector<RoadLaid> Advance(int64_t Points) {
    Buildings().Built += Points * kWorkPerUnit;
    std::vector<RoadLaid> Laid;
    AdvanceCityProjects(&Registry, &Laid);
    return Laid;
  }
};
}  // namespace

// ------------------------------------------------------------- the rules

TEST_CASE("Roads - a road tile halves the cost of a step, and nothing else "
          "changes it") {
  CHECK_EQ(TravelCost(BiomeType::Plains, false), 1.f);
  CHECK_EQ(TravelCost(BiomeType::Plains, true), kRoadTravelCost);
  CHECK_EQ(TravelCost(BiomeType::Ice, false), 4.f);
  CHECK_EQ(TravelCost(BiomeType::Ice, true), 4.f * kRoadTravelCost);
  CHECK_LT(kRoadTravelCost, 1.f);
}

TEST_CASE("RoadMap - a tile has a road once, and the map says when it "
          "changed") {
  RoadMap Map;
  CHECK_FALSE(Map.Has(5));
  CHECK_FALSE(Map.Has(UINT32_MAX));
  const uint64_t Before = Map.Changes();
  CHECK(Map.Add(5));
  CHECK_FALSE(Map.Add(5));
  CHECK(Map.Has(5));
  CHECK_FALSE(Map.Has(4));
  CHECK_NE(Map.Changes(), Before);
  CHECK(Map.Add(2));
  CHECK(Map.Tiles() == std::vector<uint32_t>{5, 2});
  const uint64_t Built = Map.Changes();
  Map.Clear();
  CHECK_FALSE(Map.Has(5));
  CHECK(Map.Tiles().empty());
  CHECK_NE(Map.Changes(), Built);
  // a registry has one map, made on first use
  entt::registry Registry;
  CHECK(FindRoads(Registry) == nullptr);
  RoadsOf(&Registry).Add(1);
  CHECK(FindRoads(Registry)->Has(1));
  CHECK_EQ(&RoadsOf(&Registry), FindRoads(Registry));
}

TEST_CASE("BiomeMaskOf - one bit for each biome listed") {
  CHECK_EQ(BiomeMaskOf({}), BiomeMask{0});
  const BiomeMask Mask = BiomeMaskOf({BiomeType::Ocean, BiomeType::Ice});
  CHECK(MaskAllows(Mask, BiomeType::Ocean));
  CHECK(MaskAllows(Mask, BiomeType::Ice));
  CHECK_FALSE(MaskAllows(Mask, BiomeType::Plains));
}

// ------------------------------------------------------------- planning

TEST_CASE("PlanRoad - the tiles after the start, ending at the goal, none "
          "where there is no way") {
  const Globe& G = TestGlobe();
  const Route Way = FindRoute(G);
  REQUIRE_FALSE(Way.Path.empty());
  CHECK_EQ(Way.Path.back(), Way.To);
  const BiomeMask Mask = BiomeMaskOf(Land());
  for (const uint32_t Tile : Way.Path) {
    CHECK(MaskAllows(Mask, G.GetTile(Tile).GetBiome()));
  }
  Pathfinder::RegionCache Regions;
  // nowhere to go, off the globe, or onto ground the road can't cross
  CHECK(PlanRoad(G, &Regions, nullptr, Mask, Way.From, Way.From).empty());
  CHECK(PlanRoad(G, &Regions, nullptr, Mask, Way.From, InvalidTileID).empty());
  CHECK(PlanRoad(G, &Regions, nullptr, Mask, InvalidTileID, Way.To).empty());
  CHECK(PlanRoad(G, &Regions, nullptr, 0, Way.From, Way.To).empty());
  for (uint32_t t = 0; t < G.GetTileCount(); ++t) {
    if (G.GetTile(t).GetBiome() == BiomeType::Ocean) {
      CHECK(PlanRoad(G, &Regions, nullptr, Mask, Way.From, t).empty());
      break;
    }
  }
  // the same answer every time
  CHECK(PlanRoad(G, &Regions, nullptr, Mask, Way.From, Way.To) == Way.Path);
}

TEST_CASE("NewTiles - only the tiles with no road yet") {
  RoadMap Map;
  const std::vector<uint32_t> Path = {3, 4, 5};
  CHECK_EQ(NewTiles(nullptr, Path), 3u);
  CHECK_EQ(NewTiles(&Map, Path), 3u);
  Map.Add(4);
  CHECK_EQ(NewTiles(&Map, Path), 2u);
  CHECK_EQ(NewTiles(&Map, {}), 0u);
}

TEST_CASE("Roads - a search over roads finds a shorter way than one over "
          "bare ground, as do the lengths caravans weigh trips by") {
  const Globe& G = TestGlobe();
  const Route Way = FindRoute(G);
  REQUIRE_FALSE(Way.Path.empty());
  const BiomeMask Mask = BiomeMaskOf(Land());
  RoadMap Map;
  for (const uint32_t Tile : Way.Path) Map.Add(Tile);

  const auto Length = [&](const RoadMap* Roads) {
    AStarState Search = Pathfinder::BeginSearch(G, Way.From, Way.To);
    REQUIRE(Pathfinder::Step(Search, G, Mask, 100000, Roads) ==
            PathStatus::Found);
    return Search.Tiles.at(Way.From).GScore;
  };
  const float Bare = Length(nullptr);
  const float Roaded = Length(&Map);
  CHECK_LT(Roaded, Bare);
  CHECK_GE(Roaded, Bare * kRoadTravelCost - 1e-3f);

  TripLengths Lengths;
  while (!Lengths.Find(G, Mask, Way.From, Way.To)) Lengths.Advance(G);
  const float Without = *Lengths.Find(G, Mask, Way.From, Way.To);
  Lengths.Clear();
  while (!Lengths.Find(G, Mask, Way.From, Way.To)) {
    Lengths.Advance(G, Pathfinder::kExpansionsPerTick, &Map);
  }
  CHECK_LT(*Lengths.Find(G, Mask, Way.From, Way.To), Without);
}

TEST_CASE("Roads - a search takes a road when it is quicker, within the "
          "heuristic's bound of the cost of walking the road itself") {
  const Globe& G = TestGlobe();
  const Route Way = FindRoute(G, 6);
  REQUIRE_FALSE(Way.Path.empty());
  const BiomeMask Mask = BiomeMaskOf(Land());
  RoadMap Map;
  float OnRoad = 0.f;
  uint32_t Prev = Way.From;
  for (const uint32_t Tile : Way.Path) {
    Map.Add(Tile);
    OnRoad += (G.GetTileSurfacePosition(Tile) - G.GetTileSurfacePosition(Prev))
                  .Length() *
              TravelCost(G.GetTile(Tile).GetBiome(), true);
    Prev = Tile;
  }
  AStarState Search = Pathfinder::BeginSearch(G, Way.From, Way.To);
  REQUIRE(Pathfinder::Step(Search, G, Mask, 100000, &Map) ==
          PathStatus::Found);
  CHECK_LE(Search.Tiles.at(Way.From).GScore, OnRoad + 1e-3f);
}

// ------------------------------------------------------------- building

TEST_CASE("BuildRoad - each tile takes its points and its stone, laid in "
          "order from the city, the rest waiting") {
  const Route Way = FindRoute(TestGlobe());
  REQUIRE_GE(Way.Path.size(), 3u);
  RoadCity Town;
  Town.Order(Way);
  RoadMap Map;
  // 5 points is two tiles and half of another
  Town.Buildings().Built = 5 * kWorkPerUnit;
  const std::vector<RoadSegment> Laid =
      BuildRoad(&Map, &Town.Roads(), &Town.Buildings(), &Town.Stock());
  REQUIRE_EQ(Laid.size(), 2u);
  CHECK(Laid[0] == RoadSegment{Way.From, Way.Path[0]});
  CHECK(Laid[1] == RoadSegment{Way.Path[0], Way.Path[1]});
  CHECK(Map.Has(Way.Path[0]));
  CHECK(Map.Has(Way.Path[1]));
  CHECK_FALSE(Map.Has(Way.Path[2]));
  CHECK_EQ(Town.Stock().Stock[kStone], 98);
  CHECK_EQ(Town.Buildings().Built, 0);
  CHECK_EQ(Town.Roads().Orders.front().Done, kWorkPerUnit);
  // the half a tile left is kept and finished by the next point
  Town.Buildings().Built = kWorkPerUnit;
  CHECK_EQ(BuildRoad(&Map, &Town.Roads(), &Town.Buildings(), &Town.Stock())
               .size(),
           1u);
}

TEST_CASE("BuildRoad - with no stone the points wait, and the road goes on "
          "when stone comes") {
  const Route Way = FindRoute(TestGlobe());
  REQUIRE_FALSE(Way.Path.empty());
  RoadCity Town(0);
  Town.Order(Way);
  RoadMap Map;
  Town.Buildings().Built = 100 * kWorkPerUnit;
  CHECK(BuildRoad(&Map, &Town.Roads(), &Town.Buildings(), &Town.Stock())
            .empty());
  CHECK(Map.Tiles().empty());
  CHECK_EQ(Town.Roads().Orders.front().Done, 100 * kWorkPerUnit);
  Town.Stock().Stock[kStone] = 1;
  CHECK_EQ(BuildRoad(&Map, &Town.Roads(), &Town.Buildings(), &Town.Stock())
               .size(),
           1u);
  CHECK_EQ(Town.Stock().Stock[kStone], 0);
}

TEST_CASE("BuildRoad - a tile with a road is passed for nothing, and an "
          "order that has laid its last tile ends") {
  const Route Way = FindRoute(TestGlobe());
  REQUIRE_GE(Way.Path.size(), 3u);
  RoadCity Town(1);
  Town.Order(Way);
  RoadMap Map;
  for (std::size_t i = 0; i + 1 < Way.Path.size(); ++i) Map.Add(Way.Path[i]);
  Town.Buildings().Built = 2 * kWorkPerUnit;
  const std::vector<RoadSegment> Laid =
      BuildRoad(&Map, &Town.Roads(), &Town.Buildings(), &Town.Stock());
  REQUIRE_EQ(Laid.size(), 1u);
  CHECK(Laid[0] == RoadSegment{Way.Path[Way.Path.size() - 2], Way.To});
  CHECK(Town.Roads().Orders.empty());
  CHECK_EQ(Town.Stock().Stock[kStone], 0);
  // with no order, what construction made is dropped
  Town.Buildings().Built = kWorkPerUnit;
  CHECK(BuildRoad(&Map, &Town.Roads(), &Town.Buildings(), &Town.Stock())
            .empty());
  CHECK_EQ(Town.Buildings().Built, 0);
}

TEST_CASE("Roads - a road joins its city's line as its ticket says: before a "
          "project that joined later, after one that joined earlier") {
  const Route Way = FindRoute(TestGlobe());
  REQUIRE_GE(Way.Path.size(), 2u);
  const auto Walls = [](RoadCity* Town, int64_t Ticket) {
    Town->Projects().Available.push_back({"walls", "BUILD WALLS", 1, 0, 0});
    Town->Projects().Queued = {0};
    Town->Projects().QueuedAt = {Ticket};
  };
  {
    RoadCity Town;
    Walls(&Town, 1);
    Town.Order(Way, 0);
    CHECK_FALSE(Town.Advance(10).empty());
    CHECK_EQ(Town.Projects().Active, -1);
    CHECK_EQ(Town.Projects().Queued.size(), 1u);
  }
  {
    RoadCity Town;
    Walls(&Town, 0);
    Town.Order(Way, 1);
    // the project starts, and has the points until it is built
    CHECK(Town.Advance(10).empty());
    CHECK_EQ(Town.Projects().Active, 0);
    CHECK(Town.Advance(10).empty());
    CHECK_EQ(Town.Projects().Active, -1);
    CHECK_FALSE(Town.Advance(10).empty());
  }
}

TEST_CASE("Roads - the construction line shows a road as the state's, how "
          "many tiles are left and how far it is laid") {
  const Route Way = FindRoute(TestGlobe());
  REQUIRE_GE(Way.Path.size(), 2u);
  RoadCity Town;
  CHECK(ConstructionLine(&Town.Buildings(), &Town.Projects(), &Town.Roads())
            .empty());
  Town.Order(Way);
  std::vector<ConstructionItem> Line =
      ConstructionLine(&Town.Buildings(), &Town.Projects(), &Town.Roads());
  REQUIRE_EQ(Line.size(), 1u);
  CHECK_EQ(Line[0].Label,
           "Road, " + std::to_string(Way.Path.size()) + " tiles");
  CHECK(Line[0].Project);
  CHECK_EQ(Line[0].Percent, 0);
  Town.Advance(2);
  Line = ConstructionLine(&Town.Buildings(), &Town.Projects(), &Town.Roads());
  REQUIRE_EQ(Line.size(), 1u);
  CHECK_EQ(Line[0].Percent, static_cast<int32_t>(100 / Way.Path.size()));
  CHECK_EQ(Town.Roads().Remaining(), Way.Path.size() - 1);
}

// ------------------------------------------------------------- the order

namespace {
// a city of Spec on the route's first tile, selected by player 1, with
// Money coins in the treasury
struct OrderWorld {
  entt::registry Registry;
  ErrorReporter Reporter;
  DetachedRenderQueue NoRenderer;
  SimulationLinks Links{&NoRenderer.Queue, &TestGlobe()};
  ECSHelper Factory{&Registry, &Reporter, Links};
  Route Way = FindRoute(TestGlobe());
  entt::entity City = entt::null;

  explicit OrderWorld(int64_t Money = 1000, int Owner = kPlayer,
                      bool Roads = true) {
    REQUIRE_FALSE(Way.Path.empty());
    const Globe& G = TestGlobe();
    SetStartingMoney(&Registry, Money);
    City = Registry.create();
    Registry.emplace<TransformComponent>(
        City, G.GetTileSurfacePosition(Way.From),
        G.GetTileSurfaceNormal(Way.From));
    Registry.emplace<OwnershipComponent>(City, Owner);
    Registry.emplace<CityNameComponent>(City, "Sargot");
    Registry.emplace<SelectedComponent>(City, kPlayer);
    Registry.emplace<CityStockComponent>(City, StartingStock(TestGoods()));
    Registry.emplace<CityBuildingsComponent>(
        City, StartingBuildings(BuildingsSpec{}, {}));
    if (Roads) Registry.emplace<CityRoadsComponent>(City).Spec = TestRoad();
  }
  void Order(const Route& To) {
    Factory.Apply(BuildRoadCommand(
        kPlayer, TestGlobe().GetTileSurfacePosition(To.To)));
  }
  const CityRoadsComponent& Roads() const {
    return Registry.get<CityRoadsComponent>(City);
  }
};
}  // namespace

TEST_CASE("BuildRoadCommand - the selected city is asked for a road to the "
          "tile, and its owner pays for the tiles with no road yet") {
  OrderWorld World;
  World.Order(World.Way);
  REQUIRE_EQ(World.Roads().Orders.size(), 1u);
  const RoadOrder& Order = World.Roads().Orders.front();
  CHECK(Order.Path == World.Way.Path);
  CHECK_EQ(Order.From, World.Way.From);
  CHECK_EQ(Order.Ticket, 0);
  CHECK_EQ(MoneyOf(World.Registry, kPlayer),
           1000 - 10 * static_cast<int64_t>(World.Way.Path.size()));
  CHECK_EQ(World.Registry.get<CityBuildingsComponent>(World.City).NextTicket,
           1);

  // one with roads on all of it costs nothing and asks for nothing
  OrderWorld Built;
  for (const uint32_t Tile : Built.Way.Path) RoadsOf(&Built.Registry).Add(Tile);
  Built.Order(Built.Way);
  CHECK(Built.Roads().Orders.empty());
  CHECK_EQ(MoneyOf(Built.Registry, kPlayer), 1000);
}

TEST_CASE("BuildRoadCommand - nothing is ordered or paid for by a player "
          "who can't afford it, doesn't own the city, or asks for a road "
          "where there is no way, none to build, or no city") {
  OrderWorld Poor(5);
  Poor.Order(Poor.Way);
  CHECK(Poor.Roads().Orders.empty());
  CHECK_EQ(MoneyOf(Poor.Registry, kPlayer), 5);

  OrderWorld Foreign(1000, 2);
  Foreign.Order(Foreign.Way);
  CHECK(Foreign.Roads().Orders.empty());
  CHECK_EQ(MoneyOf(Foreign.Registry, kPlayer), 1000);

  // to where it already stands
  OrderWorld Here;
  Route Same = Here.Way;
  Same.To = Same.From;
  Here.Order(Same);
  CHECK(Here.Roads().Orders.empty());

  // onto the sea
  OrderWorld Sea;
  const Globe& G = TestGlobe();
  for (uint32_t t = 0; t < G.GetTileCount(); ++t) {
    if (G.GetTile(t).GetBiome() != BiomeType::Ocean) continue;
    Route Wet = Sea.Way;
    Wet.To = t;
    Sea.Order(Wet);
    break;
  }
  CHECK(Sea.Roads().Orders.empty());
  CHECK_EQ(MoneyOf(Sea.Registry, kPlayer), 1000);

  // a city that can't build roads, and a player with no city selected
  OrderWorld Plain(1000, kPlayer, false);
  Plain.Order(Plain.Way);
  CHECK_EQ(MoneyOf(Plain.Registry, kPlayer), 1000);
  OrderWorld Nobody;
  Nobody.Registry.remove<SelectedComponent>(Nobody.City);
  Nobody.Order(Nobody.Way);
  CHECK(Nobody.Roads().Orders.empty());
}

namespace {
// the path preview lines OrderWorld's simulation sent for Command
std::vector<UpdatePathPreviewEvent> Previewed(
    OrderWorld* World, const PreviewRoadCommand& Command) {
  std::vector<UpdatePathPreviewEvent> Lines;
  World->NoRenderer.Bus.Subscribe<UpdatePathPreviewEvent>(
      [&Lines](const UpdatePathPreviewEvent& Line) { Lines.push_back(Line); });
  World->Factory.LocalQueue->Enqueue(Command);
  while (World->Factory.HasLocalWork()) World->Factory.ApplyLocalCommands();
  World->NoRenderer.Queue.Dispatch();
  return Lines;
}
}  // namespace

TEST_CASE("PreviewRoadCommand - the way the road would go is drawn from the "
          "city to the tile, and nothing is ordered or paid for") {
  OrderWorld World;
  const std::vector<UpdatePathPreviewEvent> Lines = Previewed(
      &World, PreviewRoadCommand(
                  kPlayer, TestGlobe().GetTileSurfacePosition(World.Way.To)));
  REQUIRE_EQ(Lines.size(), 1u);
  CHECK(Lines[0].Visible);
  CHECK(Lines[0].Road);
  CHECK_EQ(Lines[0].OwnerID, kPlayer);
  REQUIRE_EQ(Lines[0].Points.size(), World.Way.Path.size() + 1);
  CHECK(Lines[0].Points.front() ==
        TestGlobe().GetTileSurfacePosition(World.Way.From));
  CHECK(Lines[0].Points.back() ==
        TestGlobe().GetTileSurfacePosition(World.Way.To));
  CHECK(World.Roads().Orders.empty());
  CHECK_EQ(MoneyOf(World.Registry, kPlayer), 1000);
}

TEST_CASE("PreviewRoadCommand - only the last place asked for is answered, "
          "by the way the road would be laid") {
  OrderWorld World;
  const Globe& G = TestGlobe();
  std::vector<UpdatePathPreviewEvent> Lines;
  World.NoRenderer.Bus.Subscribe<UpdatePathPreviewEvent>(
      [&Lines](const UpdatePathPreviewEvent& Line) { Lines.push_back(Line); });
  const Vec3 First = G.GetTileSurfacePosition(World.Way.From);
  const Vec3 Last = G.GetTileSurfacePosition(World.Way.To);
  for (const Vec3& To : {First, Last, First, Last}) {
    World.Factory.LocalQueue->Enqueue(PreviewRoadCommand(kPlayer, To));
  }
  CHECK(World.Factory.HasLocalWork());
  while (World.Factory.HasLocalWork()) World.Factory.ApplyLocalCommands();
  World.NoRenderer.Queue.Dispatch();
  REQUIRE_EQ(Lines.size(), 1u);
  CHECK(Lines[0].Points.back() == Last);

  World.Order(World.Way);
  const std::vector<uint32_t>& Laid = World.Roads().Orders.front().Path;
  REQUIRE_EQ(Lines[0].Points.size(), Laid.size() + 1);
  for (std::size_t i = 0; i < Laid.size(); ++i) {
    CHECK(Lines[0].Points[i + 1] == G.GetTileSurfacePosition(Laid[i]));
  }

  // a preview the end of the game finds waiting goes with it
  World.Factory.Apply(PreviewRoadCommand(kPlayer, Last));
  REQUIRE(World.Factory.HasLocalWork());
  World.Factory.LinkBus->Publish(ClearWorldEvent());
  CHECK_FALSE(World.Factory.HasLocalWork());
}

TEST_CASE("CancelPathPreviewCommand - a road preview not yet answered is "
          "dropped, and only that player's") {
  OrderWorld World;
  std::vector<UpdatePathPreviewEvent> Lines;
  World.NoRenderer.Bus.Subscribe<UpdatePathPreviewEvent>(
      [&Lines](const UpdatePathPreviewEvent& Line) { Lines.push_back(Line); });
  const PreviewRoadCommand Ask(
      kPlayer, TestGlobe().GetTileSurfacePosition(World.Way.To));

  World.Factory.Apply(Ask);
  World.Factory.Apply(CancelPathPreviewCommand(kPlayer + 1));
  CHECK(World.Factory.HasLocalWork());
  World.Factory.Apply(CancelPathPreviewCommand(kPlayer));
  CHECK_FALSE(World.Factory.HasLocalWork());
  World.Factory.ApplyLocalCommands();
  World.NoRenderer.Queue.Dispatch();
  REQUIRE_EQ(Lines.size(), 2u);
  CHECK_FALSE(Lines[0].Visible);
  CHECK_FALSE(Lines[1].Visible);

  // and the next one asked for is answered as ever
  World.Factory.Apply(Ask);
  while (World.Factory.HasLocalWork()) World.Factory.ApplyLocalCommands();
  World.NoRenderer.Queue.Dispatch();
  REQUIRE_EQ(Lines.size(), 3u);
  CHECK(Lines[2].Visible);
}

TEST_CASE("BeginRoadSearch - stepped a little at a time it finds the way "
          "PlanRoad does") {
  const Globe& G = TestGlobe();
  Pathfinder::RegionCache Regions;
  const OrderWorld World;
  const BiomeMask Mask = BiomeMaskOf(
      World.Registry.get<CityRoadsComponent>(World.City).Spec.Biomes);
  std::optional<AStarState> Search =
      BeginRoadSearch(G, &Regions, Mask, World.Way.From, World.Way.To);
  REQUIRE(Search.has_value());
  PathStatus Status = PathStatus::InProgress;
  for (int i = 0; i < 1000 && Status == PathStatus::InProgress; ++i) {
    Status = Pathfinder::Step(*Search, G, Mask, 1);
  }
  REQUIRE(Status == PathStatus::Found);
  const std::deque<uint32_t> Path = Pathfinder::ReconstructPath(*Search);
  CHECK(std::vector<uint32_t>(Path.begin(), Path.end()) ==
        PlanRoad(G, &Regions, nullptr, Mask, World.Way.From, World.Way.To));
  CHECK_FALSE(BeginRoadSearch(G, &Regions, Mask, World.Way.From,
                              World.Way.From));
  CHECK_FALSE(BeginRoadSearch(G, &Regions, 0, World.Way.From, World.Way.To));
}

TEST_CASE("PreviewRoadCommand - a way the city can't lay hides the line") {
  const auto Hidden = [](OrderWorld* World, const Vec3& To, int Player) {
    const std::vector<UpdatePathPreviewEvent> Lines =
        Previewed(World, PreviewRoadCommand(Player, To));
    return Lines.size() == 1u && !Lines[0].Visible && Lines[0].Points.empty();
  };
  const Globe& G = TestGlobe();

  // to where it stands
  OrderWorld Here;
  CHECK(Hidden(&Here, G.GetTileSurfacePosition(Here.Way.From), kPlayer));

  // onto the sea
  OrderWorld Sea;
  for (uint32_t t = 0; t < G.GetTileCount(); ++t) {
    if (G.GetTile(t).GetBiome() != BiomeType::Ocean) continue;
    CHECK(Hidden(&Sea, G.GetTileSurfacePosition(t), kPlayer));
    break;
  }

  // a city that isn't theirs, one that can't build roads, and no city
  OrderWorld Foreign(1000, 2);
  CHECK(Hidden(&Foreign, G.GetTileSurfacePosition(Foreign.Way.To), kPlayer));
  OrderWorld Plain(1000, kPlayer, false);
  CHECK(Hidden(&Plain, G.GetTileSurfacePosition(Plain.Way.To), kPlayer));
  OrderWorld Nobody;
  Nobody.Registry.remove<SelectedComponent>(Nobody.City);
  CHECK(Hidden(&Nobody, G.GetTileSurfacePosition(Nobody.Way.To), kPlayer));
}

TEST_CASE("SplitRoad - the tiles between the cities are shared, the near half "
          "in order and the far half from the end city back") {
  const RoadSplit Even = SplitRoad({1, 2, 3, 4, 5});
  CHECK(Even.Near == std::vector<uint32_t>{1, 2});
  CHECK(Even.Far == std::vector<uint32_t>{4, 3});
  // an odd number between them: the middle tile goes to one city, the same
  // one each time, and across paths both cities get it
  int NearGot = 0;
  int FarGot = 0;
  for (uint32_t Mid = 0; Mid < 64; ++Mid) {
    const RoadSplit Odd = SplitRoad({100, Mid + 200, 300, 400});
    CHECK_EQ(Odd.Near.size() + Odd.Far.size(), 3u);
    CHECK_EQ(Odd.Near.front(), 100u);
    CHECK_EQ(Odd.Far.front(), 300u);
    const RoadSplit Again = SplitRoad({100, Mid + 200, 300, 400});
    CHECK_EQ(Odd.Near, Again.Near);
    (Odd.Near.size() == 2 ? NearGot : FarGot)++;
  }
  CHECK_GT(NearGot, 0);
  CHECK_GT(FarGot, 0);
  // too short to share
  CHECK(SplitRoad({1, 2}).Near == std::vector<uint32_t>{1, 2});
  CHECK(SplitRoad({1, 2}).Far.empty());
  CHECK(SplitRoad({7}).Far.empty());
  CHECK(SplitRoad({}).Near.empty());
}

namespace {
// a second city on the route's last tile, of Owner's, which can lay roads
entt::entity AddPartner(OrderWorld* World, int Owner = kPlayer,
                        bool Roads = true) {
  const Globe& G = TestGlobe();
  const entt::entity Partner = World->Registry.create();
  World->Registry.emplace<TransformComponent>(
      Partner, G.GetTileSurfacePosition(World->Way.To),
      G.GetTileSurfaceNormal(World->Way.To));
  World->Registry.emplace<OwnershipComponent>(Partner, Owner);
  World->Registry.emplace<CityStockComponent>(Partner,
                                              StartingStock(TestGoods()));
  World->Registry.emplace<CityBuildingsComponent>(
      Partner, StartingBuildings(BuildingsSpec{}, {}));
  if (Roads) {
    World->Registry.emplace<CityRoadsComponent>(Partner).Spec =
        TestRoad();
  }
  return Partner;
}
}  // namespace

TEST_CASE("BuildRoadCommand - a road ordered near another of the player's "
          "cities goes to it, each city laying the half nearest it") {
  OrderWorld World;
  const entt::entity Partner = AddPartner(&World);
  // a little way off the city, as a cursor would be
  const Vec3 Near = TestGlobe().GetTileSurfacePosition(World.Way.To) +
                    Vec3(0.001f, 0.f, 0.f) * TestGlobe().GetRadius();
  World.Factory.Apply(BuildRoadCommand(kPlayer, Near));

  const RoadSplit Expected = SplitRoad(World.Way.Path);
  REQUIRE_EQ(World.Roads().Orders.size(), 1u);
  CHECK(World.Roads().Orders.front().Path == Expected.Near);
  CHECK_EQ(World.Roads().Orders.front().From, World.Way.From);
  const auto& Theirs = World.Registry.get<CityRoadsComponent>(Partner);
  REQUIRE_EQ(Theirs.Orders.size(), 1u);
  CHECK(Theirs.Orders.front().Path == Expected.Far);
  CHECK_EQ(Theirs.Orders.front().From, World.Way.To);
  // each has its own place in its own line
  CHECK_EQ(World.Registry.get<CityBuildingsComponent>(Partner).NextTicket, 1);
  // the halves are within one tile of each other's size
  CHECK_LE(std::abs(static_cast<int>(Expected.Near.size()) -
                   static_cast<int>(Expected.Far.size())),
           1);
  // paid once, for every tile laid
  CHECK_EQ(MoneyOf(World.Registry, kPlayer),
           1000 - 10 * static_cast<int64_t>(Expected.Near.size() +
                                            Expected.Far.size()));
}

TEST_CASE("BuildRoadCommand - another player's city, or one that can't "
          "build roads, takes no share, and a road past the snap distance "
          "goes where it was asked") {
  const Globe& G = TestGlobe();
  OrderWorld Foreign;
  const entt::entity Theirs = AddPartner(&Foreign, 2);
  Foreign.Order(Foreign.Way);
  CHECK(Foreign.Roads().Orders.front().Path == Foreign.Way.Path);
  CHECK(Foreign.Registry.get<CityRoadsComponent>(Theirs).Orders.empty());

  OrderWorld Plain;
  const entt::entity Quiet = AddPartner(&Plain, kPlayer, false);
  Plain.Order(Plain.Way);
  CHECK(Plain.Roads().Orders.front().Path == Plain.Way.Path);
  CHECK_FALSE(Plain.Registry.all_of<CityRoadsComponent>(Quiet));

  // a tile well clear of the partner is not the partner's
  OrderWorld Far;
  AddPartner(&Far);
  const Vec3 PartnerAt = G.GetTileSurfacePosition(Far.Way.To);
  for (uint32_t Tile = 0; Tile < G.GetTileCount(); ++Tile) {
    const Vec3 At = G.GetTileSurfacePosition(Tile);
    if ((At - PartnerAt).Length() < G.GetRadius() * 2.f * kRoadSnapFraction ||
        Tile == Far.Way.From) {
      continue;
    }
    Route Elsewhere = Far.Way;
    Elsewhere.To = Tile;
    Far.Order(Elsewhere);
    if (!Far.Roads().Orders.empty()) {
      CHECK(Far.Roads().Orders.front().Path.back() == Tile);
      break;
    }
  }
}

TEST_CASE("PreviewRoadCommand - near another of the player's cities, the line "
          "runs all the way to it") {
  OrderWorld World;
  AddPartner(&World);
  const Vec3 Near = TestGlobe().GetTileSurfacePosition(World.Way.To) +
                    Vec3(0.001f, 0.f, 0.f) * TestGlobe().GetRadius();
  const std::vector<UpdatePathPreviewEvent> Lines =
      Previewed(&World, PreviewRoadCommand(kPlayer, Near));
  REQUIRE_EQ(Lines.size(), 1u);
  CHECK(Lines[0].Visible);
  CHECK(Lines[0].Points.back() ==
        TestGlobe().GetTileSurfacePosition(World.Way.To));
}

TEST_CASE("BuildRoadCommand - cities lay their roads at the same time, "
          "each from its own work and stone") {
  OrderWorld World;
  const entt::entity Partner = AddPartner(&World);
  for (const entt::entity City : {World.City, Partner}) {
    World.Registry.emplace<CityProjectsComponent>(City);
    World.Registry.get<CityStockComponent>(City).Stock[kStone] = 100;
  }
  World.Order(World.Way);
  REQUIRE_FALSE(World.Roads().Orders.empty());
  auto& Theirs = World.Registry.get<CityRoadsComponent>(Partner);
  REQUIRE_FALSE(Theirs.Orders.empty());

  // only the near city has work to put into its road
  World.Registry.get<CityBuildingsComponent>(World.City).Built =
      2 * kWorkPerUnit;
  std::vector<RoadLaid> Laid;
  AdvanceCityProjects(&World.Registry, &Laid);
  REQUIRE_EQ(Laid.size(), 1u);
  CHECK(Laid[0].City == World.City);

  // then both have, in the one tick, and the far city lays its own tile
  World.Registry.get<CityBuildingsComponent>(World.City).Built =
      2 * kWorkPerUnit;
  World.Registry.get<CityBuildingsComponent>(Partner).Built = 2 * kWorkPerUnit;
  Laid.clear();
  AdvanceCityProjects(&World.Registry, &Laid);
  CHECK(std::any_of(Laid.begin(), Laid.end(), [Partner](const RoadLaid& Each) {
    return Each.City == Partner;
  }));
}

TEST_CASE("BuildRoadCommand - the two halves of a shared road are joined "
          "across the middle") {
  OrderWorld World;
  const entt::entity Partner = AddPartner(&World);
  for (const entt::entity City : {World.City, Partner}) {
    World.Registry.emplace<CityProjectsComponent>(City);
    World.Registry.get<CityStockComponent>(City).Stock[kStone] = 1000;
  }
  World.Order(World.Way);
  const RoadSplit Split = SplitRoad(World.Way.Path);
  REQUIRE_FALSE(Split.Far.empty());
  std::vector<RoadLaid> Laid;
  for (int i = 0; i < 200; ++i) {
    for (const entt::entity City : {World.City, Partner}) {
      World.Registry.get<CityBuildingsComponent>(City).Built =
          2 * kWorkPerUnit;
    }
    AdvanceCityProjects(&World.Registry, &Laid);
  }
  CHECK(std::any_of(Laid.begin(), Laid.end(), [&Split](const RoadLaid& Each) {
    return Each.Segment.From == Split.Near.back() &&
               Each.Segment.To == Split.Far.back() ||
           Each.Segment.From == Split.Far.back() &&
               Each.Segment.To == Split.Near.back();
  }));
}

TEST_CASE("BuildRoadCommand - once built, the road is on every tile of the "
          "route, and the same orders give the same state") {
  const auto Build = [] {
    OrderWorld World;
    World.Order(World.Way);
    auto& Stock = World.Registry.get<CityStockComponent>(World.City);
    Stock.Stock[kStone] = 100;
    World.Registry.emplace<CityProjectsComponent>(World.City);
    std::vector<RoadLaid> Laid;
    for (int i = 0; i < 200 && !World.Roads().Orders.empty(); ++i) {
      World.Registry.get<CityBuildingsComponent>(World.City).Built +=
          kWorkPerUnit;
      AdvanceCityProjects(&World.Registry, &Laid);
    }
    CHECK(World.Roads().Orders.empty());
    for (const uint32_t Tile : World.Way.Path) {
      CHECK(FindRoads(World.Registry)->Has(Tile));
    }
    CHECK_EQ(Laid.size(), World.Way.Path.size());
    CHECK_EQ(Laid.front().Segment.From, World.Way.From);
    CHECK_EQ(Laid.back().Segment.To, World.Way.To);
    return HashSimulation(World.Registry);
  };
  CHECK_EQ(Build(), Build());
}

TEST_CASE("StateHash - a road changes it, and a game with none hashes as "
          "it did") {
  entt::registry Registry;
  const uint64_t None = HashSimulation(Registry);
  RoadsOf(&Registry);
  CHECK_EQ(HashSimulation(Registry), None);
  RoadsOf(&Registry).Add(7);
  const uint64_t One = HashSimulation(Registry);
  CHECK_NE(One, None);
  RoadsOf(&Registry).Add(8);
  CHECK_NE(HashSimulation(Registry), One);
}

// ------------------------------------------------------------- walking

TEST_CASE("Roads - a unit walks a road tile at twice its speed") {
  const Globe& G = TestGlobe();
  const auto OneTick = [&G](bool Road) {
    DetachedRenderQueue NoRenderer;
    SimulationLinks Links = NoRenderer.Links();
    Links.World = &G;
    WorldManager WM(Links);
    const uint32_t Next = G.GetTile(0).GetNeighbor(0);
    const entt::entity Unit = WM.CompFactory->SpawnUnit(SpawnUnitCommand(
        "walker", "unit.gltf", "walker_ent", G.GetTileSurfacePosition(0),
        G.GetTileSurfaceNormal(0),
        AllBiomes(), 100.f, 0.1f, 5.f, 1, 1.f));
    WM.Step();
    if (Road) {
      // the registry is the simulation's own: a test may set the ground up
      RoadsOf(const_cast<entt::registry*>(&WM.GetRegistry())).Add(Next);
    }
    MovableComponent* Mover =
        WM.CompFactory->TryGetComponent<MovableComponent>(Unit);
    Mover->Speed = 1e-3f;
    Mover->Path = {Next};
    WM.Step();
    return (WM.CompFactory->TryGetComponent<TransformComponent>(Unit)
                ->Position -
            G.GetTileSurfacePosition(0))
        .Length();
  };
  const float Bare = OneTick(false);
  REQUIRE_GT(Bare, 0.f);
  CHECK_EQ(OneTick(true) / Bare, doctest::Approx(1.f / kRoadTravelCost)
                                     .epsilon(0.01));
}

// ------------------------------------------------------------- the data

namespace {
// a catalogue with one city, whose Extra JSON follows its population, or why
// it was refused
std::optional<EntityCatalogue> Catalogue(const std::string& Extra,
                                         std::string* Why) {
  const std::string Json = "{ " + TestGoodsJson() +
                           R"("destroy_label": "DES",
    "found_without_selection": [ "town" ],
    "blueprints": [ { "name": "town", "label": "TOWN", "archetype": "city",
      "biomes": [ "Plains" ], "pick_radius": 0.02, "pick_height": 0.03,
      "units_per_minute": 0, "population": { "start": 100,
      "seconds_per_person": 10, "capacity": 500, "mix": { "peasants": 40,
      "skilled": 20, "noble": 5, "wealthy": 10, "garrison": 25 } })" +
                           Extra + "} ] }";
  return EntityCatalogue::Parse(Json, Why);
}

std::string RoadJson(const std::string& Fields) {
  return ", \"road\": { " + Fields + " }";
}
}  // namespace

TEST_CASE("Catalogue - a city's road is its points, cost, good, units and "
          "biomes, and one that is missing or out of range is refused") {
  std::string Why;
  const auto Good = Catalogue(
      RoadJson(R"("points": 2, "cost": 10, "good": "stone", "units": 1,
                  "biomes": [ "Plains", "Forest" ])"),
      &Why);
  REQUIRE_MESSAGE(Good.has_value(), Why);
  const RoadSpec& Spec = Good->Find("town")->Road;
  CHECK_EQ(Spec.Points, 2);
  CHECK_EQ(Spec.Cost, 10);
  CHECK_EQ(Spec.Good, "stone");
  CHECK_EQ(Spec.Units, 1);
  CHECK(Spec.Biomes ==
        std::vector<BiomeType>{BiomeType::Plains, BiomeType::Forest});
  CHECK(Spec.Enabled());
  // none without one
  REQUIRE(Catalogue("", &Why).has_value());
  CHECK_FALSE(Catalogue("", &Why)->Find("town")->Road.Enabled());

  for (const char* Bad : {
           R"("points": 0, "cost": 10, "good": "stone", "units": 1,
              "biomes": [ "Plains" ])",
           R"("points": 2, "cost": 10, "good": "stone", "units": -1,
              "biomes": [ "Plains" ])",
           R"("points": 2, "cost": 10, "good": "mud", "units": 1,
              "biomes": [ "Plains" ])",
           R"("points": 2, "cost": 10, "good": "stone", "units": 1,
              "biomes": [ ])",
           R"("points": 2, "cost": 10, "good": "stone", "units": 1,
              "biomes": [ "Moon" ])"}) {
    CHECK_FALSE(Catalogue(RoadJson(Bad), &Why).has_value());
  }
  CHECK_FALSE(Catalogue(", \"road\": 3", &Why).has_value());
}

TEST_CASE("Catalogue - the game's own city can build roads, and has a port "
          "whose ships sail the sea") {
  std::string Why;
  const std::optional<EntityCatalogue> Real =
      EntityCatalogue::Load(EntityCatalogue::DefaultPath(), &Why);
  REQUIRE_MESSAGE(Real.has_value(), Why);
  const EntityBlueprint* City = Real->Find("city");
  REQUIRE(City != nullptr);
  CHECK(City->Road.Enabled());
  const auto Port = std::find_if(
      City->Buildings.Buildings.begin(), City->Buildings.Buildings.end(),
      [](const BuildingSpec& B) { return B.Name == "port"; });
  REQUIRE(Port != City->Buildings.Buildings.end());
  CHECK(Port->Trades());
  CHECK(Port->Caravan.Biomes == std::vector<BiomeType>{BiomeType::Ocean});
  const auto Post = std::find_if(
      City->Buildings.Buildings.begin(), City->Buildings.Buildings.end(),
      [](const BuildingSpec& B) { return B.Name == "trading_post"; });
  REQUIRE(Post != City->Buildings.Buildings.end());
  // more for less to run
  CHECK_GT(Port->Caravan.Capacity, Post->Caravan.Capacity);
  CHECK_LT(Port->Caravan.Running, Post->Caravan.Running);
}

// ------------------------------------------------------------- the wheel

TEST_CASE("Wheel - a selected city that can build roads offers BUILD ROAD, "
          "and a city of another player, or one that can't, doesn't") {
  const auto Roads = [](const OrderWorld& World) {
    int Found = 0;
    for (const WheelOption& Option : World.Factory.WheelOptionsFor(kPlayer)) {
      if (Option.Kind == WheelActionKind::Road) ++Found;
    }
    return Found;
  };
  CHECK_EQ(Roads(OrderWorld()), 1);
  CHECK_EQ(Roads(OrderWorld(1000, 2)), 0);
  CHECK_EQ(Roads(OrderWorld(1000, kPlayer, false)), 0);
}
