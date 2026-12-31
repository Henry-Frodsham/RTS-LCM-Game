// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "engine/core/CameraSnapshot.h"
#include "sim/CityHousing.h"
#include "sim/Caravans.h"
#include "sim/CityBuildings.h"
#include "sim/CityPopulation.h"
#include "sim/CityResources.h"
#include "sim/Globe.h"
#include "sim/PlacementSurvey.h"
#include "sim/WorldEvent.h"

// what other threads send an instance on its one inbox
// (GameInstance::LocalQueue) about the world, as data. GameInstance hands
// each to the class that acts on it, on the instance's own thread

// what the simulation made of one of this player's select commands, or of a
// unit in their selection dying (see SelectionResult). sent by the world
// thread, in the order it handled them
struct SelectionResultEvent {
  SelectionResult Result;
  explicit SelectionResultEvent(SelectionResult R) : Result(std::move(R)) {}
};

// unit production the player's cities made in one tick. sent by the world
// thread at the end of each tick that made any
struct UnitProgressEvent {
  float Progress;
  explicit UnitProgressEvent(float Amount) : Progress(Amount) {}
};

// the people in the city on the player's management tab (SelectionResult::
// City), by class, the most its housing holds, and the share of each class's
// needs met (CityPopulationComponent::Met). sent by the world thread at the
// end of a tick when they differ from the last the player was sent
// Living, Income and Savings are as CityPopulationComponent has them, but
// Savings in whole coins a head
// one part of a class's spread: a kind of building by its label, and how
// many heads work in it, or how many coins of it the class owns
struct SpreadShare {
  std::string Label;
  int64_t Amount;
  bool operator==(const SpreadShare&) const = default;
};

struct CityPopulationEvent {
  ClassCounts Heads;
  int32_t Capacity;
  ClassCounts Met;
  ClassCounts Living{};
  ClassCounts Income{};
  ClassCounts Savings{};
  // where each class works, by kind of building, or for a class that invests
  // (Invests above none), what it has put into each kind of building in any
  // city: those of its savings that went into buildings
  ClassCounts Invests{};
  std::array<std::vector<SpreadShare>, kSocialClassCount> Spread{};
  // where each class's income comes from: its wages less taxes as one part,
  // then the dividends of its stakes in each kind of building
  std::array<std::vector<SpreadShare>, kSocialClassCount> Earnings{};
  explicit CityPopulationEvent(const ClassCounts& Counts,
                               int32_t Most = kNoCapacity,
                               const ClassCounts& Shares = AllMet())
      : Heads(Counts), Capacity(Most), Met(Shares) {}
  bool operator==(const CityPopulationEvent&) const = default;
};

// the player's money (Treasury.h), sent by the world thread at the end of a
// tick when it differs from the last they were sent, and Trend: what their
// cities made them a minute on their last turns, below none for a loss, and
// Pool: the whole coins their cities' classes have in the investment pool
struct MoneyEvent {
  int64_t Money;
  int64_t Trend;
  int64_t Pool;
  explicit MoneyEvent(int64_t Amount, int64_t Gaining = 0, int64_t Pooled = 0)
      : Money(Amount), Trend(Gaining), Pool(Pooled) {}
  bool operator==(const MoneyEvent&) const = default;
};

// what the road last previewed would cost the player to lay. not Valid when
// there is no road to the tile, which the player is shown nothing for.
// Position is the one asked about, so an answer that arrives after the cursor
// has moved on can be told from the latest
struct RoadQuoteEvent {
  Vec3 Position = Vec3::Zero();
  bool Valid = false;
  // every tile of it already has a road
  bool Nothing = false;
  bool Affordable = false;
  int64_t Price = 0;
};

// the first of the player's own caravans they have selected, or none, sent
// when it changes
struct CaravanEvent {
  std::optional<CaravanReport> Caravan;
  explicit CaravanEvent(std::optional<CaravanReport> Report)
      : Caravan(std::move(Report)) {}
  bool operator==(const CaravanEvent&) const = default;
};

// the same city's market: its stock, supply, demand and price of each
// resource, sent as its people are
struct CityResourcesEvent {
  MarketReport Market;
  explicit CityResourcesEvent(const MarketReport& Report) : Market(Report) {}
  bool operator==(const CityResourcesEvent&) const = default;
};

// the same city's buildings, each by its label, with its level, the heads
// it employs at that level and how many work it, each class's heads with no
// job, and the security its workers keep. sent as its people are
// one holder of a building and what they paid for it: "State", or a class
// of a city, "Nobles of Sargot"
struct OwnerShare {
  std::string Holder;
  int64_t Paid;
  bool operator==(const OwnerShare&) const = default;
};

// Profit is in whole coins a minute, StateShare the percent of it its
// city's owner owns, Owners each holder of it, a holder once, Cost what
// funding a level of it costs: none if it can't be funded, and BuyPrice
// what buying out its private owners costs: none with none
// what a building's work used of one good a minute, in whole coins
struct GoodCost {
  std::string Good;
  int32_t Cost;
  bool operator==(const GoodCost&) const = default;
};

struct BuildingReport {
  std::string Label;
  int32_t Level;
  int32_t Places;
  int32_t Filled;
  std::string Name;
  int32_t Profit = 0;
  int32_t StateShare = 100;
  int64_t Cost = 0;
  int64_t BuyPrice = 0;
  // what it sold its goods for a minute, as Profit is
  int32_t Revenue = 0;
  // what that went on a minute, in whole coins
  int32_t Inputs = 0;
  int32_t Upkeep = 0;
  int32_t Wages = 0;
  // Inputs by good, those it used
  std::vector<GoodCost> InputGoods;
  std::vector<OwnerShare> Owners;
  // private investors are already building a level of it
  bool Investing = false;
  bool operator==(const BuildingReport&) const = default;
};
// one of a city's problems (FindProblems), its job or class and its good
// by label: either empty where the problem has none
struct ProblemReport {
  ProblemKind Kind;
  std::string Subject;
  std::string Good;
  int32_t Amount;
  bool NoneComing = false;
  bool operator==(const ProblemReport&) const = default;
};
// one thing the city is building or has waiting (ConstructionLine): who pays
// for it, as its owners are named, and how far it is
struct ConstructionReport {
  std::string Label;
  std::string Payer;
  int32_t Percent = 0;
  bool Project = false;
  bool Open = false;
  bool operator==(const ConstructionReport&) const = default;
};
struct CityBuildingsEvent {
  std::vector<BuildingReport> Buildings;
  // what it is building, then what waits, in the order it will be built
  std::vector<ConstructionReport> Construction;
  ClassCounts Idle;
  int32_t Security;
  // what an employed head of each class is paid a minute, in hundredths
  ClassCounts Wages{};
  // its worst problems, worst first
  std::vector<ProblemReport> Problems;
  // a village's parent city, or for a city that founds villages, how many it
  // has of the most it may: none and none for neither
  std::string Parent;
  int32_t Villages = 0;
  int32_t MaxVillages = 0;
  CityBuildingsEvent(std::vector<BuildingReport> Reports,
                     const ClassCounts& Jobless, int32_t Kept)
      : Buildings(std::move(Reports)), Idle(Jobless), Security(Kept) {}
  bool operator==(const CityBuildingsEvent&) const = default;
};

// what the same city can build, and how far it is with the project under
// way: Active indexes Projects, or is -1 for none, and Percent is 0 to 100.
// Goods names what the projects' materials index. sent as its people are
struct CityProjectsEvent {
  std::vector<CityProjectSpec> Projects;
  int32_t Active;
  int32_t Percent;
  std::vector<ResourceSpec> Goods;
  // the projects waiting their turn, as indexes into Projects, next first
  std::vector<int32_t> Queued;
  CityProjectsEvent(std::vector<CityProjectSpec> Available, int32_t Under,
                    int32_t Done)
      : Projects(std::move(Available)), Active(Under), Percent(Done) {}
  bool operator==(const CityProjectsEvent&) const = default;
};

// the player's camera as the render side last drew it, and the globe it was
// drawn over (null before there is one). sent by the main thread at the
// end of every frame, for each viewport a device controls. the instance
// builds its cursor rays from this rather than asking for them. UiCover is
// where the player's UI showed that frame (OverlayController::CoverOf): a
// press on it is the UI's, and selects nothing behind it
struct CameraFrameEvent {
  CameraSnapshot Camera;
  const Globe* World;
  std::vector<ScreenRect> UiCover;
  CameraFrameEvent(const CameraSnapshot& Snapshot, const Globe* Drawn,
                   std::vector<ScreenRect> Cover = {})
      : Camera(Snapshot), World(Drawn), UiCover(std::move(Cover)) {}
};
