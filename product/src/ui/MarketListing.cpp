// Copyright (c) 2026 Henry Frodsham
#include "ui/MarketListing.h"

#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace {
bool Contains(const std::string& Text, const std::string& Part) {
  const auto Same = [](char A, char B) {
    return std::tolower(static_cast<unsigned char>(A)) ==
           std::tolower(static_cast<unsigned char>(B));
  };
  return std::search(Text.begin(), Text.end(), Part.begin(), Part.end(),
                     Same) != Text.end();
}

bool Passes(MarketFilter Filter, int64_t Net) {
  return Filter == MarketFilter::All ||
         (Filter == MarketFilter::Short ? Net < 0 : Net > 0);
}
}  // namespace

MarketSort NextSort(MarketSort Sort) {
  switch (Sort) {
    case MarketSort::Catalogue:
      return MarketSort::NetUp;
    case MarketSort::NetUp:
      return MarketSort::NetDown;
    case MarketSort::NetDown:
      break;
  }
  return MarketSort::Catalogue;
}

int64_t NetOf(const MarketReport& Market, std::size_t Good) {
  const auto At = [Good](const ResourceCounts& Counts) -> int64_t {
    return Good < Counts.size() ? Counts[Good] : 0;
  };
  return At(Market.Supply) - At(Market.Demand);
}

MarketCounts CountGoods(const MarketReport& Market) {
  MarketCounts Counts;
  Counts.All = Market.Goods.size();
  for (std::size_t g = 0; g < Market.Goods.size(); ++g) {
    const int64_t Net = NetOf(Market, g);
    Counts.Short += Net < 0;
    Counts.Surplus += Net > 0;
  }
  return Counts;
}

std::vector<std::size_t> ListGoods(const MarketReport& Market,
                                   MarketFilter Filter, MarketSort Sort,
                                   const std::string& Search) {
  std::vector<std::size_t> Listed;
  for (std::size_t g = 0; g < Market.Goods.size(); ++g) {
    if (Passes(Filter, NetOf(Market, g)) &&
        Contains(Market.Goods[g].Label, Search)) {
      Listed.push_back(g);
    }
  }
  if (Sort != MarketSort::Catalogue) {
    const bool Up = Sort == MarketSort::NetUp;
    std::stable_sort(Listed.begin(), Listed.end(),
                     [&](std::size_t A, std::size_t B) {
                       const int64_t NetA = NetOf(Market, A);
                       const int64_t NetB = NetOf(Market, B);
                       return Up ? NetA < NetB : NetA > NetB;
                     });
  }
  return Listed;
}

void PriceHistory::Record(const ResourceCounts& Prices) {
  if (!Samples.empty() && Samples.back().size() != Prices.size()) {
    Samples.clear();
  }
  if (!Samples.empty() && Samples.back() == Prices) return;
  Samples.push_back(Prices);
  if (Samples.size() > kLength) Samples.erase(Samples.begin());
}

std::vector<int32_t> PriceHistory::Of(std::size_t Good) const {
  std::vector<int32_t> Prices;
  for (const ResourceCounts& Sample : Samples) {
    if (Good < Sample.size()) Prices.push_back(Sample[Good]);
  }
  return Prices;
}
