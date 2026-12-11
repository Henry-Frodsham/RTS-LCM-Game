// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <vector>

#include <entt/entt.hpp>

#include "sim/CityPopulation.h"
#include "sim/CityResources.h"

// a city's jobs: slots of work, each filled by one head of the job's class,
// and only filled jobs bring anything in. a city starts with a number of
// slots its blueprint gives, which buildings and projects will add to
// (docs/CityEconomy.md)

// one kind of job, as a city's blueprint lists it. a job has either Fixed
// slots, or a share of the rest weighed by the land round the city:
// Weights[biome] per tile of it. each filled slot brings in PerMinute
// hundredths of each resource a minute, and adds Security to the city's.
// it uses up Inputs a minute to do so, and brings in nothing while the
// city's stock can't cover them, and wears out Upkeep a minute, which it
// works without when there is none. both are what the city's market sees
// demand for (CityResources.h)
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
  bool operator==(const JobSpec&) const = default;
};

// a city's: Slots in all, its land Rings tiles out from its own, and its
// kinds of job in priority order. a class fills its earlier jobs first
struct JobsSpec {
  int32_t Slots = 0;
  int32_t Rings = 0;
  std::vector<JobSpec> Jobs;
};

struct CityJobsComponent {
  std::vector<JobSpec> Jobs;
  // per job, in Jobs' order: its slots, the soft cap its player keeps it
  // under (its slots to begin with, never more), and how many work it
  std::vector<int32_t> Slots;
  std::vector<int32_t> Caps;
  std::vector<int32_t> Filled;
  // each class's heads left without a job
  ClassCounts Idle{};
  // what the filled guard jobs, and any other, keep
  int32_t Security = 0;
};

// each job's slots, in Spec's order: its Fixed ones, then what is left of
// Spec.Slots shared out by the jobs' weight over Land. shares are rounded
// down and the slots that loses go to the largest remainders, earlier jobs
// first on a tie. none of the rest are handed out when nothing weighs on
// Land
std::vector<int32_t> JobSlots(const JobsSpec& Spec, const BiomeCounts& Land);

// a city with Spec's jobs on Land, none filled yet
CityJobsComponent StartingJobs(const JobsSpec& Spec, const BiomeCounts& Land);

// fills City's jobs from Heads, each class into its jobs in order up to each
// one's cap, and recounts who is idle and its security
void FillJobs(CityJobsComponent* City, const ClassCounts& Heads);

// moves the cap on City's job called Job by Delta, kept within 0 and its
// slots. false, and nothing changed, if it has no such job
bool AdjustJobCap(CityJobsComponent* City, const std::string& Job,
                  int32_t Delta);

// one tick of work for every city: its jobs filled from its people, each in
// priority order using up what it needs from the stock and adding what it
// brings in, and the market's supply, demand and prices taken from that
void WorkJobs(entt::registry* Registry);
