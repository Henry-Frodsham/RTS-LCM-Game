// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "sim/CityPopulation.h"
#include "sim/CityResources.h"
#include "sim/SimClock.h"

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
// each resource a minute, and adds Security to the city's. its rates are
// indexed as its city's goods are (CityResources.h), and a good past the end
// of one is none of it.
// it uses up Inputs a minute to do so, and works only as much of the time
// as the city's stock covers them. it wears out Upkeep a minute, and works
// slower without it (BuildingsSpec::WithoutUpkeep). both are what the city's
// market sees demand for (CityResources.h)
struct BuildingSpec {
  std::string Name;
  std::string Label;
  ClassCounts Staff{};
  int32_t Levels = 0;
  bool HasLevels = false;
  std::array<int32_t, kBiomeCount> Land{};
  ResourceCounts PerMinute{};
  ResourceCounts Inputs{};
  ResourceCounts Upkeep{};
  int32_t Security = 0;
  bool operator==(const BuildingSpec&) const = default;
  // the heads one level employs
  int32_t StaffPerLevel() const;
  bool IsLand() const;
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

struct CityBuildingsComponent {
  std::vector<BuildingSpec> Buildings;
  // per building, in Buildings' order: its levels, the most it can have,
  // and how many heads work it
  std::vector<int32_t> Levels;
  std::vector<int32_t> MaxLevels;
  std::vector<int32_t> Filled;
  // every building's index, those whose work is worth most a worker first
  // (RankBuildings), and the ticks until they are ranked again
  std::vector<int32_t> Order;
  int32_t TicksToRank = 0;
  // per building, as of the last tick of work: the share of its full work
  // it did, out of kWholeShare, and the good that held it back most, or
  // kNoGood
  std::vector<int32_t> Output;
  std::vector<int32_t> ShortOf;
  // each class's heads left without a job
  ClassCounts Idle{};
  // what the filled guard posts, and any other, keep
  int32_t Security = 0;
  // as BuildingsSpec has it
  int32_t WithoutUpkeep = 100;
  // it works once every WorkEvery ticks, each time for all of them, and
  // TicksToWork is how many ticks until its next turn (WorkBuildings)
  int32_t WorkEvery = 1;
  int32_t TicksToWork = 0;

  // the heads building i employs at its level, of Class or of all classes
  int32_t Places(std::size_t i) const;
  int32_t Places(std::size_t i, std::size_t Class) const;
};

// the ticks between a game city's turns of work: a second's. cities take
// their turns spread across the second (StaggerWork), so the economy costs
// about the same every tick however many cities there are
inline constexpr int32_t kTicksPerWork =
    static_cast<int32_t>(1.f / kSimTickSeconds + 0.5f);

// has City work every kTicksPerWork ticks, its first turn picked by Entity
// so that cities are spread across the second alike on every peer
void StaggerWork(CityBuildingsComponent* City, entt::entity Entity);

// the most levels Building can have on Land: its Land hundredths a tile,
// rounded down, or kNoLevelCap for a building that isn't a land building
int32_t MaxLevels(const BuildingSpec& Building, const BiomeCounts& Land);

// a city with Spec's buildings on Land, none filled yet: each at its
// Levels, or a land building without them at Spec.LandStart percent of its
// cap, rounded up. never above its cap
CityBuildingsComponent StartingBuildings(const BuildingsSpec& Spec,
                                         const BiomeCounts& Land);

// adds Levels to City's building called Name, up to its cap. the levels
// added, none for a building it hasn't
int32_t AddLevels(CityBuildingsComponent* City, const std::string& Name,
                  int32_t Levels);

// the ticks between one ranking of a city's buildings and the next: often
// enough for workers to drift to what pays, seldom enough that prices
// settle between
inline constexpr float kSecondsBetweenRanks = 30.f;

// fills City's buildings from Heads: each class into the buildings that
// employ it in City's Order, each up to its places for that class. recounts
// who is idle and its security
void FillBuildings(CityBuildingsComponent* City, const ClassCounts& Heads);

// what a worker's work in each of City's buildings is worth a minute at
// Prices, what it makes less what it uses up, into City's Order, worth most
// first and in list order on a tie
void RankBuildings(CityBuildingsComponent* City, const ResourceCounts& Prices);

// one tick of work: every city whose turn it is works all the ticks since
// its last (CityBuildingsComponent::WorkEvery). each turn has its buildings
// ranked every kSecondsBetweenRanks by the prices on its market and filled
// from its people, each in that order using up what it needs from the stock
// and adding what it brings in, and the market's supply, demand and prices
// taken from that. a building's pace is set by how much of its upkeep the
// stock covers, and the share of the turn it works by how much of its
// inputs at that pace it covers. it makes, uses up its inputs and wears out
// its upkeep in step with both, so a building short of something slows down
// rather than stops. a city's demand also counts a kStockMinutes share of
// the materials of every project it can build, so its market keeps enough
// to start each. then its people's needs are met from what is left
// (CityPopulation.h), and an owned city pays its owner (Treasury.h) the
// taxes of its employed. last, each player's cities trade as one market
// (TradeMarkets)
void WorkBuildings(entt::registry* Registry);

// the most a player's traders raise their sale prices by, out of
// kWholeShare: half as much again
inline constexpr int32_t kMaxTradeBonus = 5000;

// each player's cities as one market: a price for each good from all their
// supply, demand and stock together, and their stock shared out by what
// each city wants of it, so one city's surplus meets another's shortage.
// whatever the market keeps beyond kStockMinutes of what it wants is sold,
// at its price raised by its traders (PopulationSpec::Trade, at most
// kMaxTradeBonus), for its player. a city with no owner is a market of its
// own, and sells nothing. a city whose goods differ from its player's first
// city's trades alone
// with Due, only the markets whose first city is among them trade
void TradeMarkets(entt::registry* Registry,
                  const std::vector<entt::entity>* Due = nullptr);

// what a city's tab warns of, worst first: a class short of a good it needs
// (Subject its class, Good the good, Amount the percent met), a building
// slowed by a good it lacks (Subject its index, Amount the percent of its
// work done), a good its stock can hold no more of, its housing full, and a
// class with places but some heads out of work (Amount the heads)
enum class ProblemKind : uint8_t {
  Short,
  Slowed,
  StoreFull,
  HousingFull,
  Idle
};
struct CityProblem {
  ProblemKind Kind;
  int32_t Subject = -1;
  int32_t Good = kNoGood;
  int32_t Amount = 0;
  bool operator==(const CityProblem&) const = default;
};

// the most problems a city's tab shows
inline constexpr std::size_t kMaxProblems = 3;

// a city's worst kMaxProblems problems as of its last tick of work: each
// kind in ProblemKind's order, the worst of a kind first, and a tie in
// order of class, building or good
std::vector<CityProblem> FindProblems(const CityBuildingsComponent& Buildings,
                                      const CityPopulationComponent& People,
                                      const CityStockComponent& Stock);
