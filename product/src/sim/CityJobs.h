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

// a city's jobs: slots of work, each filled by one head of the job's class,
// and only filled jobs bring anything in. a city starts with a number of
// slots its blueprint gives, which buildings and projects will add to
// (docs/CityEconomy.md)

// how a city's player wants a job worked: before any of its class's other
// jobs (First), in order of what a worker's work in it is worth (Auto), or
// not at all (Off). each mode's key in blueprints and its caption on the
// jobs window, in JobMode order
enum class JobMode : uint8_t { Auto, First, Off, Count };
struct JobModeName {
  const char* Key;
  const char* Label;
};
inline constexpr std::array<JobModeName, 3> kJobModeNames = {{
    {"auto", "AUTO"},
    {"first", "FIRST"},
    {"off", "OFF"},
}};

// one kind of job, as a city's blueprint lists it. a job has either Fixed
// slots, or a share of the rest weighed by the land round the city:
// Weights[biome] per tile of it. each filled slot brings in PerMinute
// hundredths of each resource a minute, and adds Security to the city's.
// its rates are indexed as its city's goods are (CityResources.h), and a
// good past the end of one is none of it.
// it uses up Inputs a minute to do so, and works only as much of the time
// as the city's stock covers them. it wears out Upkeep a minute, and works
// slower without it (JobsSpec::WithoutUpkeep). both are what the city's
// market sees demand for (CityResources.h). Mode is how it is worked to
// begin with
struct JobSpec {
  std::string Name;
  std::string Label;
  SocialClass Class = SocialClass::Unskilled;
  int32_t Fixed = 0;
  std::array<int32_t, kBiomeCount> Weights{};
  ResourceCounts PerMinute{};
  ResourceCounts Inputs{};
  ResourceCounts Upkeep{};
  int32_t Security = 0;
  JobMode Mode = JobMode::Auto;
  bool operator==(const JobSpec&) const = default;
};

// a city's: Slots in all to begin with, and PerHundred more for every 100
// of its people, its land Rings tiles out from its own, and its kinds of
// job in priority order. a class fills its earlier jobs first.
// WithoutUpkeep is the percent of its pace a worker keeps with none of its
// upkeep, rising evenly to all of it with all of it
struct JobsSpec {
  int32_t Slots = 0;
  int32_t PerHundred = 0;
  int32_t Rings = 0;
  int32_t WithoutUpkeep = 100;
  std::vector<JobSpec> Jobs;
};

struct CityJobsComponent {
  std::vector<JobSpec> Jobs;
  // per job, in Jobs' order: its slots, how its player wants it worked,
  // and how many work it
  std::vector<int32_t> Slots;
  std::vector<JobMode> Modes;
  std::vector<int32_t> Filled;
  // every job's index, the jobs whose work is worth most a worker first
  // (RankJobs), and the ticks until they are ranked again
  std::vector<int32_t> Order;
  int32_t TicksToRank = 0;
  // per job, as of the last tick of work: the share of its full work it
  // did, out of kWholeShare, and the good that held it back most, or
  // kNoGood
  std::vector<int32_t> Output;
  std::vector<int32_t> ShortOf;
  // each class's heads left without a job
  ClassCounts Idle{};
  // what the filled guard jobs, and any other, keep
  int32_t Security = 0;
  // as JobsSpec has it
  int32_t WithoutUpkeep = 100;
  // what its slots are shared out from: its land, its slots before its
  // people's (JobsSpec::Slots, and what its projects have added since), the
  // slots each 100 of its people add, and the slots in all, as last shared
  BiomeCounts Land{};
  int32_t BaseSlots = 0;
  int32_t PerHundred = 0;
  int32_t SlotTotal = 0;
  // it works once every WorkEvery ticks, each time for all of them, and
  // TicksToWork is how many ticks until its next turn (WorkJobs)
  int32_t WorkEvery = 1;
  int32_t TicksToWork = 0;
};

// the ticks between a game city's turns of work: a second's. cities take
// their turns spread across the second (StaggerWork), so the economy costs
// about the same every tick however many cities there are
inline constexpr int32_t kTicksPerWork =
    static_cast<int32_t>(1.f / kSimTickSeconds + 0.5f);

// has City work every kTicksPerWork ticks, its first turn picked by Entity
// so that cities are spread across the second alike on every peer
void StaggerWork(CityJobsComponent* City, entt::entity Entity);

// each job's slots, in Spec's order: its Fixed ones, then what is left of
// Spec.Slots shared out by the jobs' weight over Land. shares are rounded
// down and the slots that loses go to the largest remainders, earlier jobs
// first on a tie. none of the rest are handed out when nothing weighs on
// Land
std::vector<int32_t> JobSlots(const JobsSpec& Spec, const BiomeCounts& Land);

// a city with Spec's jobs on Land, none filled yet
CityJobsComponent StartingJobs(const JobsSpec& Spec, const BiomeCounts& Land);

// shares City's slots out again (JobSlots) if a city of Heads people has
// more or fewer in all than when they were last shared: its BaseSlots, and
// PerHundred for every 100 of them
void GrowJobs(CityJobsComponent* City, int32_t Heads);

// the ticks between one ranking of a city's jobs and the next: often enough
// for workers to drift to what pays, seldom enough that prices settle
// between
inline constexpr float kSecondsBetweenRanks = 30.f;

// fills City's jobs from Heads: each class into its First jobs in priority
// order, then its Auto jobs in City's Order, each up to its slots, and none
// into its Off jobs. recounts who is idle and its security
void FillJobs(CityJobsComponent* City, const ClassCounts& Heads);

// what a worker's work in each of City's jobs is worth a minute at Prices,
// what it makes less what it uses up, into City's Order, worth most first
// and in priority order on a tie
void RankJobs(CityJobsComponent* City, const ResourceCounts& Prices);

// sets how City's job called Job is worked. false, and nothing changed, if
// it has no such job or Mode is none of JobMode's
bool SetJobMode(CityJobsComponent* City, const std::string& Job,
                JobMode Mode);

// one tick of work: every city whose turn it is works all the ticks since
// its last (CityJobsComponent::WorkEvery). each turn has its slots grown
// with its people (GrowJobs), its jobs ranked every kSecondsBetweenRanks by
// the prices on its market, filled from its people,
// each in
// priority order using up what it needs from the stock and adding what it
// brings in, and the market's supply, demand and prices taken from that.
// a job's pace is set by how much of its upkeep the stock covers, and the
// share of the tick it works by how much of its inputs at that pace it
// covers. it makes, uses up its inputs and wears out its upkeep in step
// with both, so a job short of something slows down rather than stops. a
// city's demand also counts a kStockMinutes share of the materials of
// every project it can build, so its market keeps enough to start each.
// then its people's needs are met from what is left (CityPopulation.h), and
// an owned city pays its owner (Treasury.h) the taxes of its employed.
// last, each player's cities trade as one market (TradeMarkets)
void WorkJobs(entt::registry* Registry);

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
// (Subject its class, Good the good, Amount the percent met), a job slowed
// by a good it lacks (Subject the job's index, Amount the percent of its
// work done), a good its stock can hold no more of, its housing full, and a
// class with jobs but some heads out of work (Amount the heads)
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
// order of class, job or good
std::vector<CityProblem> FindProblems(const CityJobsComponent& Jobs,
                                      const CityPopulationComponent& People,
                                      const CityStockComponent& Stock);
