// Copyright (c) 2026 Henry Frodsham
#include "sim/Roads.h"

#include <algorithm>
#include <deque>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "sim/CityBuildings.h"
#include "sim/CityResources.h"
#include "sim/Pathfinder.h"

RoadSplit SplitRoad(const std::vector<uint32_t>& Path) {
  RoadSplit Split;
  if (Path.size() < 3) {
    Split.Near = Path;
    return Split;
  }
  // the tiles between the cities, the last of Path being the end city's own
  const std::size_t Between = Path.size() - 1;
  // an odd number between them leaves a middle tile: it goes to either city,
  // picked by a hash of the tile so every peer and every replay agrees
  std::size_t NearCount = Between / 2;
  if (Between % 2 == 1 && (((Path[NearCount] * 2654435761u) >> 16) & 1) != 0) {
    ++NearCount;
  }
  Split.Near.assign(Path.begin(), Path.begin() + NearCount);
  Split.Far.assign(Path.rbegin() + 1, Path.rend() - NearCount);
  return Split;
}

BiomeMask BiomeMaskOf(const std::vector<BiomeType>& Biomes) {
  BiomeMask Mask = 0;
  for (const BiomeType Biome : Biomes) Mask |= BiomeBit(Biome);
  return Mask;
}

bool RoadMap::Add(uint32_t Tile) {
  if (Has(Tile)) return false;
  if (Tile >= Built.size()) Built.resize(std::size_t{Tile} + 1, 0);
  Built[Tile] = 1;
  Order.push_back(Tile);
  ++Count;
  return true;
}

void RoadMap::Clear() {
  Built.clear();
  Order.clear();
  ++Count;
}

RoadMap& RoadsOf(entt::registry* Registry) {
  if (RoadMap* Found = Registry->ctx().find<RoadMap>()) return *Found;
  return Registry->ctx().emplace<RoadMap>();
}

const RoadMap* FindRoads(const entt::registry& Registry) {
  return Registry.ctx().find<RoadMap>();
}

std::size_t CityRoadsComponent::Remaining() const {
  std::size_t Left = 0;
  for (const RoadOrder& Order : Orders) Left += Order.Path.size() - Order.Next;
  return Left;
}

std::optional<AStarState> BeginRoadSearch(const Globe& G,
                                          Pathfinder::RegionCache* Regions,
                                          BiomeMask Mask, uint32_t From,
                                          uint32_t To) {
  const uint32_t Count = G.GetTileCount();
  if (From == To || From >= Count || To >= Count ||
      !MaskAllows(Mask, G.GetTile(To).GetBiome()) ||
      !Pathfinder::MayConnect(Regions->Get(G, Mask), From, To)) {
    return std::nullopt;
  }
  return Pathfinder::BeginSearch(G, From, To);
}

std::vector<uint32_t> PlanRoad(const Globe& G, Pathfinder::RegionCache* Regions,
                               const RoadMap* Roads, BiomeMask Mask,
                               uint32_t From, uint32_t To) {
  std::optional<AStarState> Search =
      BeginRoadSearch(G, Regions, Mask, From, To);
  if (!Search || Pathfinder::Step(*Search, G, Mask, kRoadSearchExpansions,
                                  Roads) != PathStatus::Found) {
    return {};
  }
  const std::deque<uint32_t> Path = Pathfinder::ReconstructPath(*Search);
  return {Path.begin(), Path.end()};
}

std::size_t NewTiles(const RoadMap* Roads, const std::vector<uint32_t>& Path) {
  return static_cast<std::size_t>(
      std::count_if(Path.begin(), Path.end(), [Roads](uint32_t Tile) {
        return Roads == nullptr || !Roads->Has(Tile);
      }));
}

namespace {
// the index in Stock of the good called Key, or -1
int32_t IndexOf(const CityStockComponent& Stock, const std::string& Key) {
  for (std::size_t r = 0; r < Stock.Goods.size(); ++r) {
    if (Stock.Goods[r].Key == Key) return static_cast<int32_t>(r);
  }
  return -1;
}
}  // namespace

std::vector<RoadSegment> BuildRoad(RoadMap* Roads, CityRoadsComponent* City,
                                   CityBuildingsComponent* Buildings,
                                   CityStockComponent* Stock) {
  std::vector<RoadSegment> Laid;
  if (City->Orders.empty()) {
    Buildings->Built = 0;
    return Laid;
  }
  RoadOrder& Order = City->Orders.front();
  Order.Done += Buildings->Built;
  Buildings->Built = 0;
  const int64_t Needed = int64_t{City->Spec.Points} * kWorkPerUnit;
  const int32_t Good = IndexOf(*Stock, City->Spec.Good);
  while (Order.Next < Order.Path.size()) {
    const uint32_t Tile = Order.Path[Order.Next];
    const uint32_t Before = Order.Next == 0 ? Order.From
                                            : Order.Path[Order.Next - 1];
    if (!Roads->Has(Tile)) {
      const bool Stone = Good < 0 || Stock->Stock[Good] >= City->Spec.Units;
      if (Order.Done < Needed || !Stone) break;
      if (Good >= 0) Stock->Stock[Good] -= City->Spec.Units;
      Order.Done -= Needed;
      Roads->Add(Tile);
      Laid.push_back({Before, Tile});
      if (Order.Joins && Order.Next + 1 == Order.Path.size() &&
          Roads->Has(Order.Join)) {
        Laid.push_back({Tile, Order.Join});
      }
    }
    ++Order.Next;
  }
  if (Order.Next >= Order.Path.size()) {
    City->Orders.erase(City->Orders.begin());
  }
  return Laid;
}
