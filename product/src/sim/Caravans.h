// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include <entt/entt.hpp>

#include "engine/core/SimMath.h"
#include "sim/CityBuildings.h"
#include "sim/CityResources.h"
#include "sim/Pathfinder.h"

class EventQueue;
class Globe;

// caravans: how goods move between a player's cities, each city trading on
// its own market (docs/CityEconomy.md, milestone 2). a trading building
// (BuildingSpec::Caravan) with a level staffed has a Fleet of caravans, units
// on the map carrying their owners' coin, that carry more and cost less to
// run as its levels rise (CaravanTerms). each makes round trips from home: it
// buys
// the good that pays best at home, walks to the market it sells best at,
// sells, and buys a cargo to take on: to another of its player's markets if
// that pays more than going home, up to its building's Stops markets, then
// home to pay its owners what it made. caravans know every price of their
// player's markets as it is now

// where a caravan is on its round trip
enum class CaravanLeg : uint8_t { Home, Out, Back };

struct CaravanComponent {
  // the city and trading building it belongs to, and the market it is
  // trading with, while it is away: the one it is heading for or, going
  // home, the last it traded in. Source is where its cargo was bought, and
  // Stops the markets it has traded in on this trip
  entt::entity Home = entt::null;
  int32_t Building = 0;
  entt::entity Market = entt::null;
  entt::entity Source = entt::null;
  int32_t Stops = 0;
  CaravanLeg Leg = CaravanLeg::Home;
  // Cargo units of Good, and its Purse, in kMoneyPerCoin a coin
  int32_t Good = kNoGood;
  int32_t Cargo = 0;
  int64_t Purse = 0;
  // whole coins its trip was expected to earn over its wages when it set
  // out (Trip::Earns)
  int64_t Expected = 0;
  // whether the render side has been told to hide it, as it waits in a city
  bool Hidden = false;
  bool operator==(const CaravanComponent&) const = default;
};

// a caravan as its player sees it when they select it: its home city's
// name and its building's label, where it is on its trip and the market
// it trades with, the label of what it carries and how much, and its purse
// and what its trip was expected to earn, in whole coins
struct CaravanReport {
  std::string Home;
  std::string Building;
  CaravanLeg Leg = CaravanLeg::Home;
  std::string Market;
  std::string Good;
  int32_t Cargo = 0;
  int64_t Purse = 0;
  int64_t Expected = 0;
  bool operator==(const CaravanReport&) const = default;
};

// Caravan's report. names it can't find are empty
CaravanReport ReportCaravan(const entt::registry& Registry,
                            entt::entity Caravan);

// the name a caravan of the city called Home goes by, on its banner and its
// panel: "Sargot city caravan"
std::string CaravanTitle(const std::string& Home);

// of each good, what caravans carry away from City: what they bought there
// and are taking elsewhere
ResourceCounts Outgoing(const entt::registry& Registry, entt::entity City);

// of each good, what caravans carry to City, by the city they bought it in
// and by its name, the names in order
std::vector<MarketSource> Sources(const entt::registry& Registry,
                                  entt::entity City);

// Amount of Good bought in one market to sell in another, for Gain whole
// coins over what it cost
struct Trade {
  int32_t Good = kNoGood;
  int32_t Amount = 0;
  int64_t Gain = 0;
};

// what of each good From can spare a caravan: its stock beyond kStockMinutes
// of what it wants itself. none below none
int32_t Spare(const CityStockComponent& From, std::size_t Good);

// the trade of up to Capacity units, as far as Purse (kMoneyPerCoin a coin)
// pays for at From's prices, that gains most selling at To, none if none
// gains. To's price is as it would be with what is on its way there and
// the cargo itself in its stock, so caravans don't all chase one gap; and
// no more is taken than To can store. it tries the whole load, a half and a
// quarter, as a small market may pay more for less, but none of fewer than
// MinLoad units
Trade BestTrade(const CityStockComponent& From, const CityStockComponent& To,
                int32_t Capacity, int64_t Purse, int32_t MinLoad = 1);

// the lengths of the ways between cities' tiles, each a step's length times
// the cost of the tile it enters, as units walk them: so a trip's time is
// its length over its speed. found by the pathfinder a little each tick,
// one search to a city serving every way to it, and kept until the globe
// changes (or Clear, as when roads are built)
class TripLengths {
 public:
  // a way there is none of
  static constexpr float kNoWay = -1.f;

  // the length of the way From to To for a mover of Mask on G, or kNoWay.
  // none while it is still being found, and asked for. the ways are as the
  // roads were when they were found
  std::optional<float> Find(const Globe& G, BiomeMask Mask, uint32_t From,
                            uint32_t To);
  // steps the searches asked for, the first first, with at most Expansions
  // node expansions, over the roads of Roads if given
  void Advance(const Globe& G, int Expansions = Pathfinder::kExpansionsPerTick,
               const RoadMap* Roads = nullptr);
  void Clear();
  bool Searching() const { return !Searches.empty(); }

 private:
  struct Search {
    AStarState State;
    std::vector<uint32_t> Starts;
  };
  // by mask, start and goal
  std::map<std::tuple<BiomeMask, uint32_t, uint32_t>, float> Known;
  // by mask and goal
  std::map<std::pair<BiomeMask, uint32_t>, Search> Searches;
  const Globe* For = nullptr;
};

// the ticks a caravan at Speed takes there and back on a way of Length
int64_t TripTicks(float Length, float Speed);

// what a caravan eats walking Distance, at Market's prices, in kMoneyPerCoin
// a coin, at Running percent of what the spec's Food asks (CaravanTerms)
int64_t FoodCost(const CityStockComponent& Market, const CaravanSpec& Caravan,
                 float Distance, int32_t Running = 100);

// a market a caravan could trade with: its city, the length of the way to it
// (TripLengths), and the percent off the trip's food and wages a trip there
// costs (a village and its parent's, TradeDiscount)
struct TradePartner {
  entt::entity City = entt::null;
  const CityStockComponent* Stock = nullptr;
  float Length = 0.f;
  int32_t Discount = 0;
};

// a round trip from Home: the market, the trade out, and what the trip
// earns over its workers' wages and the ticks it takes, in kMoneyPerCoin a
// coin. Food is what the caravan eats on the way there and back, out of its
// purse, and Gross is what the trade gains less it. no Market if none earns
// anything
struct Trip {
  entt::entity Market = entt::null;
  Trade Out;
  int64_t Earns = 0;
  int64_t Ticks = 0;
  int64_t Gross = 0;
  int64_t Food = 0;
};

// the trip that earns most from Home for a caravan of Building, its staff
// paid Wages: the trade out and the best trade back together, less the
// trip's wages and the food it eats, so a near trade of a small gain can beat
// a far one of a larger. the first partner's on a tie. the caravan is as a
// building of Level levels makes it (TermsAt)
Trip BestTrip(const CityStockComponent& Home, const BuildingSpec& Building,
              const ClassCounts& Wages,
              const std::vector<TradePartner>& Partners, int32_t Level = 1);

// a market a caravan in one could go on to rather than home: its city and
// stock, the length of the way to it and of the way from it home
struct HopPartner {
  entt::entity City = entt::null;
  const CityStockComponent* Stock = nullptr;
  float Length = 0.f;
  float ToHome = 0.f;
};

// where a caravan goes on to: the market, the trade it makes for it here, and
// what going there gains over going straight home with the best trade for
// home, less the food and the wages of the longer way, in kMoneyPerCoin a
// coin. no City if none gains
struct Hop {
  entt::entity City = entt::null;
  Trade Out;
  int64_t Extra = 0;
  int64_t Food = 0;
};

// the hop from Here of a caravan of Building with Purse (kMoneyPerCoin a
// coin), whose way home from Here is HereToHome long, its staff paid Wages:
// the partner that gains most, the first on a tie, for a building of Level
// levels
Hop BestHop(const CityStockComponent& Here, const CityStockComponent& Home,
            const BuildingSpec& Building, const ClassCounts& Wages,
            int64_t Purse, float HereToHome,
            const std::vector<HopPartner>& Partners, int32_t Level = 1);

// each tick, after WorkBuildings: on a city's turn, each of its trading
// buildings weighs its best trip (TradeWorth) and, with a level staffed,
// gains caravans up to its Fleet, its owners paying in the purse of each. a
// caravan at home sets out on its best trip on its city's turn, its purse
// made up to what its building's staffed levels give it (TermsAt), the ways
// to its player's other cities weighed by Lengths (a city whose way isn't
// found yet is passed over, and asked for), or goes if its building has
// more caravans than its Fleet or has no levels, paying its purse back. one
// that has arrived sells its cargo, then buys a cargo for its next market
// (BestHop) or for home, or at home pays its owners what its purse has
// gained. one whose market is gone, or whose way is blocked, heads home; one
// whose home is gone, or that can't get home, is lost. nothing happens
// without G
void RunCaravans(entt::registry* Registry, EventQueue* RenderQueue,
                 const Globe* G, Pathfinder::RegionCache* Regions,
                 TripLengths* Lengths);
