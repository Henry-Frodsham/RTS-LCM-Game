// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sim/CityResources.h"

// what the market window lists of a city's market: which goods, in what
// order, and how each one's price has gone

// the goods shown by their net, supply less demand: those in want, or those
// in surplus. a good in balance is shown by All alone
enum class MarketFilter { All, Short, Surplus };
// the order goods are listed in: the catalogue's, or by net, the most in
// want first or the greatest surplus first
enum class MarketSort { Catalogue, NetUp, NetDown };

// the order after Sort, as pressing its heading steps through them
MarketSort NextSort(MarketSort Sort);

// a good's net a minute in hundredths, none for one past the end of a count
int64_t NetOf(const MarketReport& Market, std::size_t Good);

struct MarketCounts {
  std::size_t All = 0;
  std::size_t Short = 0;
  std::size_t Surplus = 0;
};
MarketCounts CountGoods(const MarketReport& Market);

// the goods, by index in Market, that Filter lets through and whose label has
// Search in it, whatever the case, in Sort's order. goods of an equal net are
// kept in the catalogue's order
std::vector<std::size_t> ListGoods(const MarketReport& Market,
                                   MarketFilter Filter, MarketSort Sort,
                                   const std::string& Search);

// each good's last few prices, one for every time its market's prices
// changed, oldest first
class PriceHistory {
 public:
  static constexpr std::size_t kLength = 8;

  // notes Prices as the latest, if they differ from the last noted. prices
  // for a different number of goods start the history again
  void Record(const ResourceCounts& Prices);
  // Good's prices, none for one never noted
  std::vector<int32_t> Of(std::size_t Good) const;

 private:
  std::vector<ResourceCounts> Samples;
};
