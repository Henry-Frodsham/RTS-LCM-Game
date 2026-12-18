// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include "sim/CityResources.h"

// what the market window lists of a city's market: which goods, and how each
// one's price has gone

// a good's net a minute in hundredths, none for one past the end of a count
int64_t NetOf(const MarketReport& Market, std::size_t Good);

// the goods, by index in Market, whose label has Search in it, whatever the
// case, in the catalogue's order
std::vector<std::size_t> ListGoods(const MarketReport& Market,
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
