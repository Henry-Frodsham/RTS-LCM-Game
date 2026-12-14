// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "sim/Biome.h"

class Globe;

// the goods a city's workers bring in, make and use up (CityBuildings.h),
// as the catalogue's "resources" list names them (EntityBlueprints.h):
// nothing in the code names one. a good is known by its index in that list,
// and every count of goods below is indexed alike. counted in whole units,
// and worked towards in integers, so every lockstep simulation agrees on
// them (StateHash.cpp). docs/CityEconomy.md has what is still to come
struct ResourceSpec {
  // how blueprints name it, its label in the city's market window, and its
  // price when supply meets demand
  std::string Key;
  std::string Label;
  int32_t BasePrice = 0;
  bool operator==(const ResourceSpec&) const = default;
};

// the most a good's base price can be, so its price at four times that
// fits in 32 bits with room to spare
inline constexpr int32_t kMaxBasePrice = 1000000;

using ResourceCounts = std::vector<int32_t>;
// tiles of each biome, in BiomeType order
inline constexpr std::size_t kBiomeCount =
    static_cast<std::size_t>(BiomeType::Count);
using BiomeCounts = std::array<int32_t, kBiomeCount>;

// no good, where an index into a city's goods is wanted
inline constexpr int32_t kNoGood = -1;

// the index of the good called Key in Goods, or none
std::optional<std::size_t> FindResource(const std::vector<ResourceSpec>& Goods,
                                        const std::string& Key);

// a city with no limit on what it stores
inline constexpr int32_t kNoStorageLimit = 2147483647;

struct CityStockComponent {
  // the goods its market knows, and below, one count of each, each held to
  // Storage: more is sold, or lost by a city with no owner (TradeMarkets)
  std::vector<ResourceSpec> Goods;
  ResourceCounts Stock;
  int32_t Storage = kNoStorageLimit;
  // of each good, what it started with, which its market keeps back rather
  // than sell, however little is wanted (TradeMarkets)
  int32_t Reserve = 0;
  // per good, the work towards the next unit made, and towards the next
  // unit used up (CityBuildings.h)
  std::vector<int64_t> Progress;
  std::vector<int64_t> Used;
  // as of the last tick of work, in hundredths a minute: what the city's
  // workers made of each good, and what its filled jobs wanted of it,
  // whether or not they got it. and each one's price on its market
  ResourceCounts Supply;
  ResourceCounts Demand;
  ResourceCounts Prices;
  // what caravans on their way here carry of each good, which its market
  // counts towards its stock when a caravan weighs a trade (Caravans.h)
  ResourceCounts Inbound;
  // towards the next whole coin for its owner, of its taxes and its
  // buildings' profits, in kMoneyPerCoin a coin (CityBuildings.h), and as of
  // its last turn, the taxes a minute in hundredths, and those with the
  // profits, less any losses: what its owner gains a minute
  int64_t Earning = 0;
  int32_t Taxes = 0;
  int32_t Earned = 0;
};

// a city's stock of Goods, Starting of each (no more than Storage), holding
// up to Storage of each and keeping Starting of each back from its market,
// each good priced at its base until its market trades
CityStockComponent StartingStock(const std::vector<ResourceSpec>& Goods,
                                 int32_t Storage = kNoStorageLimit,
                                 int32_t Starting = 0);

// a city's market as its player sees it (CityResourcesEvent): with, of
// each good, what caravans are bringing in and carrying out (Caravans.h)
struct MarketSource {
  std::string City;
  ResourceCounts Amounts;
  bool operator==(const MarketSource&) const = default;
};

// and, of each good, what caravans bringing it in are carrying from each
// other city (Caravans.h)
struct MarketReport {
  std::vector<ResourceSpec> Goods;
  ResourceCounts Stock;
  ResourceCounts Supply;
  ResourceCounts Demand;
  ResourceCounts Prices;
  ResourceCounts Imports{};
  ResourceCounts Exports{};
  std::vector<MarketSource> Sources;
  bool operator==(const MarketReport&) const = default;
};

// a price moves from Base with the square root of demand over supply, no
// lower than a quarter of it and no higher than four times it, so 4 times
// short reads twice dear and 4 times glut half price. a stock counts
// towards supply as though it were sold off over kStockMinutes, and a
// shortfall of the kStockMinutes of demand the market wants kept, its
// reserve at least, counts towards demand the same way: so a market
// holding its target prices by its flows alone, its price climbs as its
// stock runs below that, and sags while it holds beyond it
inline constexpr int32_t kPriceSwing = 4;
inline constexpr int32_t kStockMinutes = 10;

// the price of a good worth Base, with Supply and Demand a minute (in
// hundredths), Stock units kept and Reserve of them kept back. Base with
// neither supply, stock nor demand; the most with demand and nothing to
// meet it; the least with supply and no demand
int32_t MarketPrice(int32_t Base, int32_t Supply, int32_t Demand,
                    int32_t Stock, int32_t Reserve = 0);

// a price's step from Price towards Target each time its market trades:
// kPriceDriftPercent of the way, and at least 1, so prices settle smoothly
// rather than leap with each turn's supply and demand
inline constexpr int32_t kPriceDriftPercent = 5;
int32_t DriftPrice(int32_t Price, int32_t Target);

// the tiles within Rings steps of Tile, Tile among them, by biome. none for
// an invalid tile
BiomeCounts LandAround(const Globe& World, uint32_t Tile, int32_t Rings);

// those tiles' ids, Tile first. none for an invalid tile
std::vector<uint32_t> TilesAround(const Globe& World, uint32_t Tile,
                                  int32_t Rings);

// the percent of normal output Tiles' ground gives a building working World's
// Deposit: each tile's richness in it, weighted by Weights (a building's land,
// hundredths a tile of each biome) for the tile's biome. neutral where no
// tile has a weight, or World has no such deposit
int32_t RichnessAround(const Globe& World, const std::vector<uint32_t>& Tiles,
                       std::size_t Deposit, const BiomeCounts& Weights);
