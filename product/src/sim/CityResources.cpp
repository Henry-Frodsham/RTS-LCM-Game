// Copyright (c) 2026 Henry Frodsham
#include "sim/CityResources.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>
#include <vector>

#include "sim/Globe.h"
#include "sim/SimClock.h"

BiomeCounts LandAround(const Globe& World, uint32_t Tile, int32_t Rings) {
  BiomeCounts Land{};
  if (Tile >= World.GetTileCount()) {
    return Land;
  }
  // a ring at a time out from Tile. the count doesn't depend on the order
  // tiles are found in, so neither does anything gathered from it
  std::vector<uint32_t> Seen = {Tile};
  std::vector<uint32_t> Ring = {Tile};
  for (int32_t Step = 0; Step < Rings && !Ring.empty(); ++Step) {
    std::vector<uint32_t> Next;
    for (const uint32_t From : Ring) {
      const ::Tile& Here = World.GetTile(From);
      for (uint8_t i = 0; i < Here.GetNeighborCount(); ++i) {
        const uint32_t To = Here.GetNeighbor(i);
        if (To < World.GetTileCount() &&
            std::find(Seen.begin(), Seen.end(), To) == Seen.end()) {
          Seen.push_back(To);
          Next.push_back(To);
        }
      }
    }
    Ring = std::move(Next);
  }
  for (const uint32_t Id : Seen) {
    ++Land[static_cast<std::size_t>(World.GetTile(Id).GetBiome())];
  }
  return Land;
}

CityStockComponent StartingStock(const GatheringSpec& Spec,
                                 const BiomeCounts& Land) {
  CityStockComponent City;
  int64_t Tiles = 0;
  for (std::size_t b = 0; b < kBiomeCount; ++b) {
    const int64_t Count = std::max(Land[b], int32_t{0});
    Tiles += Count;
    for (std::size_t r = 0; r < kResourceCount; ++r) {
      City.Richness[r] += Count * std::max(Spec.Yields[b][r], int32_t{0});
    }
  }
  // a unit a minute per 100 gatherers on land all of a biome yielding 1
  const int64_t TicksPerMinute = std::lround(60.f / kSimTickSeconds);
  City.WorkPerUnit = Tiles * 100 * TicksPerMinute;
  return City;
}

void GatherResources(entt::registry* Registry) {
  for (auto [Entity, City, People] :
       Registry->view<CityStockComponent, CityPopulationComponent>().each()) {
    if (City.WorkPerUnit <= 0) {
      continue;
    }
    for (std::size_t r = 0; r < kResourceCount; ++r) {
      const auto Class = static_cast<std::size_t>(kResources[r].GatheredBy);
      City.Progress[r] += People.Heads[Class] * City.Richness[r];
      const int64_t Units = City.Progress[r] / City.WorkPerUnit;
      if (Units == 0) {
        continue;
      }
      City.Progress[r] %= City.WorkPerUnit;
      City.Stock[r] = static_cast<int32_t>(
          std::min<int64_t>(City.Stock[r] + Units,
                            std::numeric_limits<int32_t>::max()));
    }
  }
}
