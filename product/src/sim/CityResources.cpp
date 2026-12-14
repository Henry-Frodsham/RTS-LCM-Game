// Copyright (c) 2026 Henry Frodsham
#include "sim/CityResources.h"

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include "sim/Deposits.h"
#include "sim/Globe.h"

std::optional<std::size_t> FindResource(const std::vector<ResourceSpec>& Goods,
                                        const std::string& Key) {
  for (std::size_t r = 0; r < Goods.size(); ++r) {
    if (Goods[r].Key == Key) return r;
  }
  return std::nullopt;
}

CityStockComponent StartingStock(const std::vector<ResourceSpec>& Goods,
                                 int32_t Storage, int32_t Starting) {
  CityStockComponent Stock;
  const std::size_t Count = Goods.size();
  Stock.Goods = Goods;
  Stock.Storage = std::max(Storage, int32_t{0});
  Stock.Reserve = std::clamp(Starting, int32_t{0}, Stock.Storage);
  Stock.Stock.assign(Count, Stock.Reserve);
  Stock.Progress.assign(Count, 0);
  Stock.Used.assign(Count, 0);
  Stock.Supply.assign(Count, 0);
  Stock.Demand.assign(Count, 0);
  Stock.Inbound.assign(Count, 0);
  Stock.Prices.resize(Count);
  for (std::size_t r = 0; r < Count; ++r) Stock.Prices[r] = Goods[r].BasePrice;
  return Stock;
}

namespace {

// the integer square root, by Newton's method, so a price can dampen
// demand over supply without floats, which lockstep peers must not
// diverge on
int64_t IntegerSqrt(int64_t N) {
  if (N <= 0) return 0;
  int64_t X = N;
  int64_t Y = (X + 1) / 2;
  while (Y < X) {
    X = Y;
    Y = (X + N / X) / 2;
  }
  return X;
}

// how much of the market wants a minute: its demand, and each unit its
// stock falls short of the kStockMinutes of demand it wants kept, its
// reserve at least, as if bought over the same. negatives count as none
int64_t Wanted(int32_t Demand, int32_t Stock, int32_t Reserve) {
  const int64_t Target =
      std::max<int64_t>(std::max<int64_t>(Demand, 0) * kStockMinutes / 100,
                        std::max<int64_t>(Reserve, 0));
  const int64_t Short = std::max<int64_t>(Target - std::max<int64_t>(Stock, 0),
                                          0);
  return std::max<int64_t>(Demand, 0) + Short * 100 / kStockMinutes;
}
}  // namespace

int32_t MarketPrice(int32_t Base, int32_t Supply, int32_t Demand,
                    int32_t Stock, int32_t Reserve) {
  const int64_t Least = std::max<int64_t>(Base / kPriceSwing, 1);
  const int64_t Most = int64_t{Base} * kPriceSwing;
  // the stock backs the price as though sold off over kStockMinutes
  const int64_t Offered =
      std::max<int64_t>(Supply, 0) +
      std::max<int64_t>(Stock, 0) * 100 / kStockMinutes;
  const int64_t WantedBy = Wanted(Demand, Stock, Reserve);
  if (Offered == 0 && WantedBy == 0) return Base;
  if (Offered == 0) return static_cast<int32_t>(Most);
  // the square root of the ratio: 4 times short reads twice dear, 4 times
  // glut half price, so producers keep nearer their tuning across swings
  constexpr int64_t kScale = 1000000;
  const int64_t Price =
      int64_t{Base} * IntegerSqrt(WantedBy * kScale) /
      IntegerSqrt(Offered * kScale);
  return static_cast<int32_t>(std::clamp(Price, Least, Most));
}

int32_t DriftPrice(int32_t Price, int32_t Target) {
  const int64_t Gap = int64_t{Target} - Price;
  if (Gap == 0) return Price;
  const int64_t Step = Gap * kPriceDriftPercent / 100;
  return static_cast<int32_t>(Price + (Step != 0 ? Step : (Gap > 0 ? 1 : -1)));
}

std::vector<uint32_t> TilesAround(const Globe& World, uint32_t Tile,
                                  int32_t Rings) {
  if (Tile >= World.GetTileCount()) {
    return {};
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
  return Seen;
}

BiomeCounts LandAround(const Globe& World, uint32_t Tile, int32_t Rings) {
  BiomeCounts Land{};
  for (const uint32_t Id : TilesAround(World, Tile, Rings)) {
    ++Land[static_cast<std::size_t>(World.GetTile(Id).GetBiome())];
  }
  return Land;
}

int32_t RichnessAround(const Globe& World, const std::vector<uint32_t>& Tiles,
                       std::size_t Deposit, const BiomeCounts& Weights) {
  int64_t Weighted = 0;
  int64_t Total = 0;
  for (const uint32_t Id : Tiles) {
    if (Id >= World.GetTileCount()) continue;
    const int64_t Weight = std::max(
        Weights[static_cast<std::size_t>(World.GetTile(Id).GetBiome())],
        int32_t{0});
    Weighted += Weight * World.GetRichness(Deposit, Id);
    Total += Weight;
  }
  return Total == 0 ? kNeutralRichness : static_cast<int32_t>(
                                             (Weighted + Total / 2) / Total);
}
