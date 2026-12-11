// Copyright (c) 2026 Henry Frodsham
#include "sim/CityResources.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "sim/Globe.h"

int32_t MarketPrice(int32_t Base, int32_t Supply, int32_t Demand,
                    int32_t Stock) {
  const int64_t Least = std::max<int64_t>(Base / kPriceSwing, 1);
  const int64_t Most = int64_t{Base} * kPriceSwing;
  const int64_t Wanted = std::max(Demand, int32_t{0});
  const int64_t Offered = int64_t{std::max(Supply, int32_t{0})} +
                          int64_t{std::max(Stock, int32_t{0})} * 100 /
                              kStockMinutes;
  if (Offered == 0) {
    return static_cast<int32_t>(Wanted == 0 ? Base : Most);
  }
  return static_cast<int32_t>(
      std::clamp(int64_t{Base} * Wanted / Offered, Least, Most));
}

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
