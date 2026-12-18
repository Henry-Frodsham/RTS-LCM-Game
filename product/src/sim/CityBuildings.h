// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "sim/Biome.h"
#include "sim/CityPopulation.h"
#include "sim/CityResources.h"
#include "sim/SimClock.h"
#include "sim/UnitBanners.h"

class Globe;

// a city's buildings: kinds of workplace, each at a level, each level
// employing some heads of one or more classes, and only filled places bring
// anything in. the land round a city caps its land buildings' levels
// (docs/CityEconomy.md)

// a building's levels without a cap
inline constexpr int32_t kNoLevelCap = 2147483647;

// one kind of building, as a city's blueprint lists it. each level employs
// Staff heads of each class, and a city starts with Levels of them. a land
// building has Land: hundredths of a level each tile of a biome round the
// city allows, which caps its levels (MaxLevels), and starts at
// BuildingsSpec::LandStart percent of its cap unless it has Levels.
// each of its workers, of whatever class, brings in PerMinute hundredths of
// each resource a minute, Construction hundredths of a construction point a
// minute towards its city's project (CityHousing.h), and adds Security to
// the city's. a new level costs its funder Cost and takes Points of
// construction (FundLevel). its rates are
// indexed as its city's goods are (CityResources.h), and a good past the end
// of one is none of it.
// it uses up Inputs a minute to do so, and works only as much of the time
// as the city's stock covers them. it wears out Upkeep a minute, and works
// slower without it (BuildingsSpec::WithoutUpkeep). both are what the city's
// market sees demand for (CityResources.h). a trading building has a
// Caravan, as many as its Fleet once a level is staffed (Caravans.h)

// a trading building's caravans: drawn with Mesh, picked by a click within
// PickRadius and PickHeight of where one stands, walking Biomes at Speed
// (world units a second), carrying up to Capacity units of one good and a
// Purse of coins its owners put in to trade with. it takes no cargo of fewer
// than MinLoad units, as a trip for less isn't worth the walk. Banner is how
// its banner shrinks and goes (BannerTier). it eats Food, in hundredths of
// each good for each unit of way it walks, bought at its home market's price
// out of its purse. it may trade in up to Stops markets on a trip (1 is one
// market, and home), each of its player's cities. a building keeps Fleet
// caravans however many levels it has. each level past the first adds Growth
// percent of the first's Capacity, Purse and MinLoad to each, and takes Saving
// percent off its running costs (food and wages), which are Running percent at
// the first level and never fall below kRunningFloor percent of that
struct CaravanSpec {
  int32_t Capacity = 0;
  int64_t Purse = 0;
  float Speed = 0.f;
  std::string Mesh;
  std::vector<BiomeType> Biomes;
  float PickRadius = 0.f;
  float PickHeight = 0.f;
  int32_t MinLoad = 1;
  BannerTier Banner;
  ResourceCounts Food{};
  int32_t Stops = 1;
  int32_t Fleet = 3;
  int32_t Growth = 0;
  int32_t Saving = 0;
  int32_t Running = 100;
  bool operator==(const CaravanSpec&) const = default;
};

inline constexpr int32_t kRunningFloor = 50;

// what a caravan carries, risks and costs to run from a building of Level
// levels (CaravanSpec). Running is a percent
struct CaravanTerms {
  int32_t Capacity = 0;
  int64_t Purse = 0;
  int32_t MinLoad = 1;
  int32_t Running = 100;
};

// Spec as a building of Level levels makes it, a level below the first as the
// first
CaravanTerms TermsAt(const CaravanSpec& Spec, int32_t Level);

struct BuildingSpec {
  std::string Name;
  std::string Label;
  // the deposit it works (Deposits.h), by key: the ground round its city
  // scales its PerMinute by that deposit's richness (WithRichness). none
  // without one
  std::string Deposit;
  ClassCounts Staff{};
  int32_t Levels = 0;
  bool HasLevels = false;
  std::array<int32_t, kBiomeCount> Land{};
  // may stand only in a city with sea in its land, without a cap
  bool Coastal = false;
  // a village's specialisation: the biomes a village founded with it may
  // stand on (Villages.h). none for any other building
  std::vector<BiomeType> Biomes;
  ResourceCounts PerMinute{};
  ResourceCounts Inputs{};
  ResourceCounts Upkeep{};
  int32_t Security = 0;
  int32_t Construction = 0;
  int64_t Cost = 0;
  int32_t Points = 0;
  CaravanSpec Caravan;
  bool operator==(const BuildingSpec&) const = default;
  // the heads one level employs
  int32_t StaffPerLevel() const;
  bool IsLand() const;
  bool Trades() const { return Caravan.Capacity > 0; }
  // a building that makes and trades nothing, as a guard post, is a
  // service: its owner pays its workers whatever it earns
  bool IsService() const;
};

// a city's: its land Rings tiles out from its own, the percent of its cap a
// land building without Levels starts at, and its kinds of building, earlier
// ones first among equals. WithoutUpkeep is the percent of its pace a worker
// keeps with none of its upkeep, rising evenly to all of it with all of it
struct BuildingsSpec {
  int32_t Rings = 0;
  int32_t WithoutUpkeep = 100;
  int32_t LandStart = 50;
  std::vector<BuildingSpec> Buildings;
};

// a share of a building: what its holder paid in, its profits and losses
// paid by what each paid against the rest. a holder is a class of a city,
// or with no city, the state: its city's owner's treasury
struct Stake {
  entt::entity City = entt::null;
  int32_t Class = 0;
  int64_t Paid = 0;
  bool operator==(const Stake&) const = default;
  bool IsState() const { return City == entt::null; }
};

// a level being built: its building's index, and who paid for it
// what a building's turn of work cost, in hundredths of money: the goods its
// work used up, those it wore, and its workers' wages
struct BuildingCosts {
  int64_t Inputs = 0;
  int64_t Upkeep = 0;
  int64_t Wages = 0;
  // Inputs by good, as Inputs is: empty with no turn of work
  std::vector<int64_t> Goods;
};

// a level funded and waiting to be built, by the Ticket it joined its
// city's construction line with (CityBuildingsComponent::NextTicket)
struct QueuedLevel {
  int32_t Building = 0;
  std::vector<Stake> Funders;
  int64_t Ticket = 0;
  bool operator==(const QueuedLevel&) const = default;
};

struct CityBuildingsComponent {
  std::vector<BuildingSpec> Buildings;
  // per building, in Buildings' order: its levels, the most it can have,
  // how many heads work it, and of each class
  std::vector<int32_t> Levels;
  std::vector<int32_t> MaxLevels;
  std::vector<int32_t> Filled;
  std::vector<ClassCounts> Staffed;
  // per building: what a worker's work in it is worth a minute
  // (RankBuildings), what it made for its owners a minute on its last turn
  // and what it sold its goods for, all in hundredths of money, and the
  // ticks it has gone unable to pay its workers (kSecondsToDecay)
  std::vector<int64_t> Worth;
  std::vector<int64_t> Profit;
  std::vector<int64_t> Revenue;
  // where each class's income came from on the last turn of work, summed
  // over its ticks. the two add up to the class's Income times its heads
  // times those ticks: its wages less taxes, and per building and class the
  // dividends of its stakes in it
  std::array<int64_t, kSocialClassCount> WagesTaken{};
  std::vector<std::array<int64_t, kSocialClassCount>> Dividend;
  // and what that went on, as Profit is
  std::vector<BuildingCosts> Spent;
  std::vector<int32_t> Losing;
  // per building, the percent of its places it hires: kStaffingStep more at
  // each ranking while it pays its workers and kStaffingStep fewer while it
  // doesn't (AdjustStaffing). a building past its end hires them all
  std::vector<int32_t> Staffing;
  // per building, who owns it. at founding the state, by its levels' cost
  std::vector<std::vector<Stake>> Owners;
  // levels funded and waiting to be built, the first being built when no
  // project is under way and none waits longer (AdvanceCityProjects), and
  // the construction done towards it. each level and each project a city
  // queues takes the next ticket, and the city builds in ticket order
  std::vector<QueuedLevel> Queue;
  // buildings, by index, the state has opened to investors for a level each:
  // they fund these as they do any other, even where one would stand part
  // empty, and it joins Queue when they do (OpenLevel)
  std::vector<int32_t> Open;
  int64_t QueueDone = 0;
  int64_t NextTicket = 0;
  // per trading building: what a worker's share of its best trip is worth
  // a minute, as RankBuildings counts Worth (Caravans.h), what its caravans
  // have brought in, or cost, since its last turn, in kMoneyPerCoin a coin,
  // and how many caravans it has
  std::vector<int64_t> TradeWorth;
  std::vector<int64_t> Traded;
  std::vector<int32_t> Caravans;
  // per trading building: what Traded has brought in and not yet paid its
  // owners, which they are paid a minute's share of each turn, so a trip's
  // profit reaches them steadily (WorkBuildings)
  std::vector<int64_t> Stream;
  // what the city's builders are owed for what it has paid to have built, in
  // kMoneyPerCoin a coin, and the construction still to do for it, kWorkPerUnit
  // a point. they are paid with the work, an even share of the fee for each
  // share of the points (PayConstructors)
  int64_t Escrow = 0;
  int64_t Unbuilt = 0;
  // what each class has put into its player's investment pool and not yet
  // spent, in kMoneyPerCoin a coin (InvestSavings)
  std::array<int64_t, kSocialClassCount> Pool{};
  // every building's index, those whose work is worth most a worker first
  // (RankBuildings), and the ticks until they are ranked again
  std::vector<int32_t> Order;
  int32_t TicksToRank = 0;
  // per building, as of the last tick of work: the share of its full work
  // it did, out of kWholeShare, and the good that held it back most, or
  // kNoGood
  std::vector<int32_t> Output;
  std::vector<int32_t> ShortOf;
  // each class's heads left without a job: a village's farmers have one
  ClassCounts Idle{};
  // what the filled guard posts, and any other, keep
  int32_t Security = 0;
  // whether its city has a project under way or a level queued, which its
  // construction buildings work only while it does, and the construction they
  // have done towards it since it last took it, kWorkPerUnit a point
  bool Constructing = false;
  int64_t Built = 0;
  // what a construction point cost its builders to make at their last turn of
  // work, in kMoneyPerCoin a coin, or none before any (ConstructionPrice)
  int64_t PointCost = 0;
  // as BuildingsSpec has it
  int32_t WithoutUpkeep = 100;
  // it works once every WorkEvery ticks, each time for all of them, and
  // TicksToWork is how many ticks until its next turn (WorkBuildings)
  int32_t WorkEvery = 1;
  int32_t TicksToWork = 0;

  // the heads building i employs at its level, of Class or of all classes
  int32_t Places(std::size_t i) const;
  int32_t Places(std::size_t i, std::size_t Class) const;
  // the heads of Class building i would hire: its Staffing share of its
  // places, rounded up
  int32_t Wanted(std::size_t i, std::size_t Class) const;
};

// work towards a unit a minute's ticks: a unit, or a construction point, is
// kWorkPerUnit of it, so rates in hundredths a minute add up without rounding
inline constexpr int64_t kWorkPerUnit = kMoneyPerCoin;

// the ticks between a game city's turns of work: a second's. cities take
// their turns spread across the second (StaggerWork), so the economy costs
// about the same every tick however many cities there are
inline constexpr int32_t kTicksPerWork =
    static_cast<int32_t>(1.f / kSimTickSeconds + 0.5f);

// has City work every kTicksPerWork ticks, its first turn picked by Entity
// so that cities are spread across the second alike on every peer
void StaggerWork(CityBuildingsComponent* City, entt::entity Entity);

// the most levels Building can have on Land: its Land hundredths a tile,
// rounded down, or kNoLevelCap for a building that isn't a land building.
// a coastal building has no cap, but none at all unless its city is on the
// Coast (its zone touches the sea, FitZone)
int32_t MaxLevels(const BuildingSpec& Building, const BiomeCounts& Land,
                  bool Coast = false);

// Spec with each building's PerMinute scaled by the percent of normal output
// the ground in Tiles gives its Deposit (RichnessAround), rounded, and kept at
// least 1 where it was above 0. a building with no deposit, or one World has
// none of, is as it was
BuildingsSpec WithRichness(const BuildingsSpec& Spec, const Globe& World,
                           const std::vector<uint32_t>& Tiles);

// a city with Spec's buildings on Land, none filled yet: each at its
// Levels, or a land building without them at Spec.LandStart percent of its
// cap, rounded up. never above its cap. with Heads, only as many of those
// levels as its people can staff, given a level of each building in list
// order, round and round, while the heads not yet placed fill it. a city on
// the Coast may have coastal buildings
CityBuildingsComponent StartingBuildings(const BuildingsSpec& Spec,
                                         const BiomeCounts& Land,
                                         const ClassCounts* Heads = nullptr,
                                         bool Coast = false);

// a new city's classes that invest (PopulationSpec::Invests) bid their
// savings for founding stakes (FoundingStakes): each buys a share of every
// building, services too, by its bid against the whole bid, at what the
// state paid for it. what they spend is gone, as what the pool pays for a
// level is (InvestSavings): nobody is paid it, so founding a city leaves its
// owner's treasury as it was. what their savings can't cover the state keeps
void FoundingStakes(CityBuildingsComponent* City,
                    CityPopulationComponent* People, entt::entity Entity);

// adds Levels to City's building called Name, up to its cap. the levels
// added, none for a building it hasn't
int32_t AddLevels(CityBuildingsComponent* City, const std::string& Name,
                  int32_t Levels);

// the ticks between one ranking of a city's buildings and the next: often
// enough for workers to drift to what pays, seldom enough that prices
// settle between
inline constexpr float kSecondsBetweenRanks = 30.f;

// whether building i of City can pay its workers Wages (hundredths of money
// a minute, by class): a service always can, as its owner pays, any can
// when its staff are paid nothing, and any other while a worker's work in
// it is worth at least its staff's average wage
bool Pays(const CityBuildingsComponent& City, std::size_t i,
          const ClassCounts& Wages);

// fills City's buildings from Heads: each class into the buildings that
// employ it in City's Order, each up to the heads of that class it wants
// (Wanted), but a construction building only while City is Constructing.
// recounts who is idle and its security
void FillBuildings(CityBuildingsComponent* City, const ClassCounts& Heads);

// the step a building's Staffing takes at each ranking, a percent of its
// places: a building hires or lets go gradually, so a chain of buildings
// settles where each pays rather than all of one hiring or leaving at once
// and swinging its market's prices
inline constexpr int32_t kStaffingStep = 25;

// steps each building's Staffing towards all its places while it can pay
// Wages (Pays), and towards none while it can't
void AdjustStaffing(CityBuildingsComponent* City, const ClassCounts& Wages);

// the percent over their cost its constructors ask for a construction point
inline constexpr int32_t kConstructionMargin = 20;

// what City's constructors ask, in coins, for Points of construction: what a
// point cost them at their last turn of work and a margin, or Cost while it
// has no constructors at work to have priced one
int64_t ConstructionPrice(const CityBuildingsComponent& City, int32_t Points,
                          int64_t Cost);

// sets Coins aside for City's construction buildings, to be paid as Points of
// construction are built, each building by the work its levels do, as they
// are its constructors' to keep (nothing set aside, with none)
void PayConstructors(CityBuildingsComponent* City, int64_t Coins,
                     int32_t Points);

// queues a level of building i of City, paid for by Funder, last in line, if
// it has room for one more counting those queued already. false, changing
// nothing, otherwise. the caller charges its cost
bool FundLevel(CityBuildingsComponent* City, std::size_t i,
               const Stake& Funder);

// opens a level of building i of City to investors, if it has room for one
// more counting those queued and opened already. false, changing nothing,
// otherwise
bool OpenLevel(CityBuildingsComponent* City, std::size_t i);

// puts what City's construction has done towards its first queued level,
// building it once done: a level more, owned by its funders as well
void BuildQueuedLevel(CityBuildingsComponent* City);

// pays Profit (kMoneyPerCoin a coin, a loss if below none) out among
// Owners by what each paid: a class of a city to its savings, no lower than
// none, and the state's share, with what rounding leaves over, returned.
// each class of Home's part is also added to Dividends, if given
int64_t PayOwners(
    entt::registry* Registry, const std::vector<Stake>& Owners, int64_t Profit,
    entt::entity Home = entt::null,
    std::array<int64_t, kSocialClassCount>* Dividends = nullptr);

// each class's heads, of Heads, that none of City's places, nor those of
// its queued levels, would employ. none below none
ClassCounts Unplaced(const CityBuildingsComponent& City,
                     const ClassCounts& Heads);

// the building of City with room for another level, counting those
// queued, whose places were all filled on its last turn, and heads of
// Heads to staff it that no other place would employ
// (Unplaced), whose level is expected to earn most for what it costs: its
// work's worth less its wage bill, over its cost, and kShortBonus percent
// more if it makes a good Stock wants more of than it gets. none that uses
// up a good Stock wants more of than it gets, as it would stand idle. -1 if
// none would earn anything. with Return, what it earns for its cost, out of
// kWhole
inline constexpr int64_t kShortBonus = 50;
int32_t BestInvestment(const CityBuildingsComponent& City,
                       const ClassCounts& Wages, const ClassCounts& Heads,
                       const CityStockComponent* Stock = nullptr,
                       int64_t* Return = nullptr);

// a city investing through its player's pool
struct InvestingCity {
  entt::entity Entity = entt::null;
  CityBuildingsComponent* City = nullptr;
  CityPopulationComponent* People = nullptr;
  const CityStockComponent* Stock = nullptr;
};

// one player's investment pool: of Cities with nothing queued, the level
// that earns most for its cost (BestInvestment), the first city's on a tie.
// while there is one, each class of each city puts its Invests percent a
// minute of its savings into its city's Pool over Ticks. once their Pools
// together hold what the level costs, it is queued in its city, each class
// of each city that put in owning a share by what it put in
void InvestSavings(const std::vector<InvestingCity>& Cities, int32_t Ticks);

// InvestSavings for each player's cities, in the order the view has them,
// and each city with no owner alone. with Due, only the pools whose first
// city is among them invest, as often as that city works
void InvestPools(entt::registry* Registry,
                 const std::vector<entt::entity>* Due = nullptr);

// whole coins the state pays building i of City's private owners to buy
// them out (BuyOut): what each paid in, and kSharePriceMinutes of its share
// of the building's profit, if it makes one. none with no private owner
inline constexpr int64_t kSharePriceMinutes = 10;
int64_t BuyOutPrice(const CityBuildingsComponent& City, std::size_t i);

// buys out building i of City's private owners: each class is paid its
// stake's price (BuyOutPrice) into its savings, and the state owns the stake
void BuyOut(entt::registry* Registry, CityBuildingsComponent* City,
            std::size_t i);

// the most of its savings a class spends a minute past its basic needs,
// in percent: so its savings last, and grow with its income
inline constexpr int64_t kSpendPercent = 10;

// how fast wages move: a percent a second. they fall only while more than
// kIdleSlackPercent of a class is out of work, as some always are between
// a city growing and its new places being built. cheaper work earns more
// for its cost (BestInvestment), so unemployment draws new levels
inline constexpr int32_t kWageDriftPercent = 1;
inline constexpr int32_t kIdleSlackPercent = 10;

// once a second, counting Ticks towards it, moves each class's wage in
// People a step towards balance with City's places for it, as last filled:
// down while more than kIdleSlackPercent of the class are idle and a
// building whose work is worth something would hire them at a lower wage,
// up while none are idle and a building that pays has places for more of
// them. idle heads nothing would employ leave it be. a step is
// kWageDriftPercent of the wage, and at least a hundredth; no wage falls
// below a hundredth
void DriftWages(CityPopulationComponent* People,
                const CityBuildingsComponent& City, int32_t Ticks);

// how long a building with levels can go unable to pay its workers before
// a level falls into disrepair
inline constexpr float kSecondsToDecay = 300.f;

// what a worker's work in each of City's buildings is worth a minute at
// Prices, what it makes less what it uses up and wears out, into City's
// Worth, and its buildings into its Order, worth most first and in list
// order on a tie
void RankBuildings(CityBuildingsComponent* City, const ResourceCounts& Prices);

// one tick of work: every city whose turn it is works all the ticks since
// its last (CityBuildingsComponent::WorkEvery). each turn has its buildings
// ranked every kSecondsBetweenRanks by the prices on its market and filled
// from its people at their wages, each in that order using up what it needs
// from the stock and adding what it brings in, and the market's supply,
// demand and prices taken from that. a building's pace is set by how much
// of its upkeep the stock covers, and the share of the turn it works by how
// much of its inputs at that pace it covers. it makes, uses up its inputs
// and wears out its upkeep in step with both, so a building short of
// something slows down rather than stops. a city's demand also counts a
// kStockMinutes share of the materials of every project it can build, so
// its market keeps enough to start each. then its people's needs are met
// from what is left (CityPopulation.h).
// each building sells what it makes and buys what it uses up and wears out
// at its market's prices, and pays its workers their class's wage: what is
// left is its profit, or loss, its owner's. each class saves its pay, less
// the taxes its owner takes (PopulationSpec::Taxes). a building with levels
// that can't pay for kSecondsToDecay loses a level. last, its wages drift
// (DriftWages), its market trades (TradeMarkets), and each player's
// cities invest together (InvestPools).
// a city with no owner pays no one its profits or taxes
void WorkBuildings(entt::registry* Registry);

// each city's market: a price for each good from its own supply, demand
// and stock, and whatever it keeps beyond kStockMinutes of what it wants,
// or its Reserve, goes out of it, its makers paid already (WorkBuildings).
// a city with no owner lets nothing go but what it can't store. goods move
// between cities only on caravans. with Due, only those cities trade
void TradeMarkets(entt::registry* Registry,
                  const std::vector<entt::entity>* Due = nullptr);

// what a city's tab warns of, worst first: a class short of a good it needs
// (Subject its class, Good the good, Amount the percent met), a building
// slowed by a good it lacks (Subject its index, Amount the percent of its
// work done), each worse with no caravan bringing the good, a good its
// stock can hold no more of, its housing full, and a class with places but
// some heads out of work (Amount the heads). Each cause comes once: the worst
// class or building lacking a good, the most idle class
enum class ProblemKind : uint8_t {
  Short,
  Slowed,
  StoreFull,
  HousingFull,
  // one of its villages (Subject indexes VillagesOf) short of a basic good,
  // or with all the people its cap holds
  VillageShort,
  VillageFull,
  Idle
};
struct CityProblem {
  ProblemKind Kind;
  int32_t Subject = -1;
  int32_t Good = kNoGood;
  int32_t Amount = 0;
  // a good short with no caravan bringing it (CityStockComponent::Inbound)
  bool NoneComing = false;
  bool operator==(const CityProblem&) const = default;
};

// the most problems a city's tab shows
inline constexpr std::size_t kMaxProblems = 3;

// a city's worst kMaxProblems problems as of its last tick of work, its
// villages' (VillageProblems) among them: each kind in ProblemKind's order,
// the worst of a kind first, and a tie in order of class, building or good
std::vector<CityProblem> FindProblems(
    const CityBuildingsComponent& Buildings,
    const CityPopulationComponent& People, const CityStockComponent& Stock,
    const std::vector<CityProblem>& Villages = {});
