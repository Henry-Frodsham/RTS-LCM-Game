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
}  // namespace

int64_t NetOf(const MarketReport& Market, std::size_t Good) {
  const auto At = [Good](const ResourceCounts& Counts) -> int64_t {
    return Good < Counts.size() ? Counts[Good] : 0;
  };
  return At(Market.Supply) - At(Market.Demand);
}

std::vector<std::size_t> ListGoods(const MarketReport& Market,
                                   const std::string& Search) {
  std::vector<std::size_t> Listed;
  for (std::size_t g = 0; g < Market.Goods.size(); ++g) {
    if (Contains(Market.Goods[g].Label, Search)) {
      Listed.push_back(g);
    }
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
