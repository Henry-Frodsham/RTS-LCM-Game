// Copyright (c) 2026 Henry Frodsham
#include "sim/CityBuildings.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "sim/CityHousing.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/Deposits.h"
#include "sim/Globe.h"
#include "sim/Roads.h"
#include "sim/SimClock.h"
#include "sim/Treasury.h"
#include "sim/Villages.h"

int32_t BuildingSpec::StaffPerLevel() const {
  int32_t Total = 0;
  for (const int32_t Heads : Staff) Total += std::max(Heads, int32_t{0});
  return Total;
}

CaravanTerms TermsAt(const CaravanSpec& Spec, int32_t Level) {
  const int64_t Past = std::max<int64_t>(Level, 1) - 1;
  const auto Grown = [&](int64_t Base) {
    return Base + Base * std::max(Spec.Growth, 0) * Past / 100;
  };
  CaravanTerms Terms;
  Terms.Capacity = static_cast<int32_t>(std::min<int64_t>(
      Grown(Spec.Capacity), std::numeric_limits<int32_t>::max()));
  Terms.Purse = Grown(Spec.Purse);
  Terms.MinLoad = static_cast<int32_t>(std::min<int64_t>(
      Grown(Spec.MinLoad), std::numeric_limits<int32_t>::max()));
  const int64_t Left =
      std::max<int64_t>(100 - std::max(Spec.Saving, 0) * Past, kRunningFloor);
  Terms.Running = static_cast<int32_t>(std::max(Spec.Running, 0) * Left / 100);
  return Terms;
}

bool BuildingSpec::IsLand() const {
  return std::any_of(Land.begin(), Land.end(),
                     [](int32_t Weight) { return Weight > 0; });
}

namespace {
// Value within none and the most an int32_t holds
int32_t Saturated(int64_t Value) {
  return static_cast<int32_t>(
      std::clamp<int64_t>(Value, 0, std::numeric_limits<int32_t>::max()));
}

// Percent a minute of Amount over Ticks, worked out without overflowing
int64_t PerMinuteShare(int64_t Amount, int64_t Percent, int64_t Ticks) {
  static const int64_t kPerMinute =
      100 * static_cast<int64_t>(std::lround(60.f / kSimTickSeconds));
  return Amount / kPerMinute * Percent * Ticks +
         Amount % kPerMinute * Percent * Ticks / kPerMinute;
}

// Holder's stake in Owners raised by what it paid, or added
void AddStake(std::vector<Stake>* Owners, const Stake& Holder) {
  for (Stake& Each : *Owners) {
    if (Each.City == Holder.City && Each.Class == Holder.Class) {
      Each.Paid += Holder.Paid;
      return;
    }
  }
  Owners->push_back(Holder);
}
}  // namespace

bool BuildingSpec::IsService() const {
  return !Trades() && std::none_of(PerMinute.begin(), PerMinute.end(),
                      [](int32_t Rate) { return Rate > 0; });
}

int32_t CityBuildingsComponent::Places(std::size_t i) const {
  return static_cast<int32_t>(std::min<int64_t>(
      int64_t{Levels[i]} * Buildings[i].StaffPerLevel(),
      std::numeric_limits<int32_t>::max()));
}

int32_t CityBuildingsComponent::Places(std::size_t i,
                                       std::size_t Class) const {
  return static_cast<int32_t>(std::min<int64_t>(
      int64_t{Levels[i]} * std::max(Buildings[i].Staff[Class], int32_t{0}),
      std::numeric_limits<int32_t>::max()));
}

int32_t CityBuildingsComponent::Wanted(std::size_t i,
                                       std::size_t Class) const {
  const int64_t Share =
      i < Staffing.size() ? std::clamp(Staffing[i], int32_t{0}, int32_t{100})
                          : 100;
  return static_cast<int32_t>((int64_t{Places(i, Class)} * Share + 99) / 100);
}

BuildingsSpec WithRichness(const BuildingsSpec& Spec, const Globe& World,
                           const std::vector<uint32_t>& Tiles) {
  BuildingsSpec Out = Spec;
  for (BuildingSpec& Building : Out.Buildings) {
    const int32_t Deposit = FindDeposit(World.GetDeposits(), Building.Deposit);
    if (Deposit < 0) continue;
    const int64_t Percent = RichnessAround(
        World, Tiles, static_cast<std::size_t>(Deposit), Building.Land);
    for (int32_t& Rate : Building.PerMinute) {
      if (Rate > 0) {
        Rate = static_cast<int32_t>(
            std::max<int64_t>((int64_t{Rate} * Percent + 50) / 100, 1));
      }
    }
  }
  return Out;
}

int32_t MaxLevels(const BuildingSpec& Building, const BiomeCounts& Land,
                  bool Coast) {
  if (Building.Coastal) {
    return Coast ? kNoLevelCap : 0;
  }
  if (!Building.IsLand()) return kNoLevelCap;
  int64_t Hundredths = 0;
  for (std::size_t b = 0; b < kBiomeCount; ++b) {
    Hundredths += int64_t{std::max(Land[b], int32_t{0})} *
                  std::max(Building.Land[b], int32_t{0});
  }
  return static_cast<int32_t>(
      std::min<int64_t>(Hundredths / 100, kNoLevelCap - 1));
}

CityBuildingsComponent StartingBuildings(const BuildingsSpec& Spec,
                                         const BiomeCounts& Land,
                                         const ClassCounts* Heads,
                                         bool Coast) {
  CityBuildingsComponent City;
  City.Buildings = Spec.Buildings;
  const int64_t Start = std::clamp(Spec.LandStart, int32_t{0}, int32_t{100});
  std::vector<int32_t> Most;
  for (std::size_t i = 0; i < City.Buildings.size(); ++i) {
    const BuildingSpec& Building = City.Buildings[i];
    const int32_t Cap = MaxLevels(Building, Land, Coast);
    const int64_t Levels = Building.HasLevels || !Building.IsLand()
                               ? std::max(Building.Levels, int32_t{0})
                               : (Cap * Start + 99) / 100;
    Most.push_back(static_cast<int32_t>(std::min<int64_t>(Levels, Cap)));
    City.MaxLevels.push_back(Cap);
    City.Order.push_back(static_cast<int32_t>(i));
  }
  if (Heads == nullptr) {
    City.Levels = Most;
  } else {
    // a level of each building in turn, as long as the heads not yet placed
    // can staff it, so every kind starts with some before any has many
    City.Levels.assign(Most.size(), 0);
    ClassCounts Left = *Heads;
    for (bool Placed = true; Placed;) {
      Placed = false;
      for (std::size_t i = 0; i < Most.size(); ++i) {
        const ClassCounts& Staff = City.Buildings[i].Staff;
        bool Fits = City.Levels[i] < Most[i];
        for (std::size_t c = 0; c < kSocialClassCount; ++c) {
          Fits = Fits && std::max(Staff[c], int32_t{0}) <= Left[c];
        }
        if (!Fits) continue;
        for (std::size_t c = 0; c < kSocialClassCount; ++c) {
          Left[c] -= std::max(Staff[c], int32_t{0});
        }
        ++City.Levels[i];
        Placed = true;
      }
    }
  }
  for (std::size_t i = 0; i < City.Buildings.size(); ++i) {
    City.Owners.push_back(
        {Stake{entt::null, 0, City.Levels[i] * City.Buildings[i].Cost}});
  }
  const std::size_t Count = City.Buildings.size();
  City.Filled.assign(Count, 0);
  City.Staffed.assign(Count, ClassCounts{});
  City.Worth.assign(Count, 0);
  City.Profit.assign(Count, 0);
  City.Revenue.assign(Count, 0);
  City.Dividend.assign(Count, {});
  City.Spent.assign(Count, {});
  City.Losing.assign(Count, 0);
  City.Staffing.assign(Count, 100);
  City.TradeWorth.assign(Count, 0);
  City.Traded.assign(Count, 0);
  City.Stream.assign(Count, 0);
  City.Caravans.assign(Count, 0);
  City.WithoutUpkeep = std::clamp(Spec.WithoutUpkeep, int32_t{0}, int32_t{100});
  return City;
}

// the classes that invest bid their savings for founding stakes: each buys
// a share of every building by its bid against the whole bid, at what the
// state paid for it. what they spend is gone, as what the pool pays for a
// level is: nobody is paid it, so the city's owner is none the richer for
// founding it. what their savings can't cover the state keeps
void FoundingStakes(CityBuildingsComponent* City,
                    CityPopulationComponent* People, entt::entity Entity) {
  // what the state paid for each building
  std::vector<int64_t> State(City->Buildings.size(), 0);
  int64_t Total = 0;
  for (std::size_t i = 0; i < City->Buildings.size(); ++i) {
    for (const Stake& Each : City->Owners[i]) {
      if (Each.IsState()) State[i] += std::max<int64_t>(Each.Paid, 0);
    }
    Total += State[i];
  }
  // each class that invests bids all its savings
  std::array<int64_t, kSocialClassCount> Bid{};
  int64_t Bids = 0;
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    if (People->Invests[c] <= 0) continue;
    Bid[c] = std::max<int64_t>(People->Savings[c], 0) / kMoneyPerCoin;
    Bids += Bid[c];
  }
  if (Total <= 0 || Bids <= 0) return;
  // a class pays its bid, capped at its share of what the state was paid
  // for, spread over every building by what the state paid for it
  std::array<int64_t, kSocialClassCount> Budget{};
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    Budget[c] = std::min(Bid[c] * Total / Bids, Bid[c]);
  }
  std::array<int64_t, kSocialClassCount> Spent{};
  for (std::size_t i = 0; i < City->Buildings.size(); ++i) {
    int64_t Sold = 0;
    for (std::size_t c = 0; c < kSocialClassCount; ++c) {
      const int64_t Part = Budget[c] * State[i] / Total;
      if (Part <= 0) continue;
      City->Owners[i].push_back({Entity, static_cast<int32_t>(c), Part});
      Spent[c] += Part;
      Sold += Part;
    }
    if (Sold <= 0) continue;
    // the state's stake shrinks by what it sold, as one stake
    auto& Owners = City->Owners[i];
    const auto Last = std::remove_if(
        Owners.begin(), Owners.end(),
        [](const Stake& Each) { return Each.IsState(); });
    Owners.erase(Last, Owners.end());
    if (State[i] - Sold > 0) {
      Owners.push_back({entt::null, 0, State[i] - Sold});
    }
  }
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    People->Savings[c] -= Spent[c] * kMoneyPerCoin;
  }
}

int32_t AddLevels(CityBuildingsComponent* City, const std::string& Name,
                  int32_t Levels) {
  for (std::size_t i = 0; i < City->Buildings.size(); ++i) {
    if (City->Buildings[i].Name != Name) continue;
    const int32_t Added = static_cast<int32_t>(std::clamp<int64_t>(
        int64_t{City->MaxLevels[i]} - City->Levels[i], 0,
        std::max(Levels, int32_t{0})));
    City->Levels[i] += Added;
    AddStake(&City->Owners[i],
             Stake{entt::null, 0, Added * City->Buildings[i].Cost});
    return Added;
  }
  return 0;
}

int64_t ConstructionPrice(const CityBuildingsComponent& City, int32_t Points,
                          int64_t Cost) {
  bool Builds = false;
  for (std::size_t i = 0; i < City.Buildings.size(); ++i) {
    Builds = Builds ||
             (City.Buildings[i].Construction > 0 && City.Levels[i] > 0);
  }
  if (!Builds || City.PointCost <= 0 || Points <= 0) return Cost;
  const int64_t Asked = City.PointCost * (100 + kConstructionMargin) / 100;
  return std::max<int64_t>(
      (Points * Asked + kMoneyPerCoin - 1) / kMoneyPerCoin, 1);
}

namespace {
// Amount shared among City's construction buildings by the work their levels
// do, added to Into. false, sharing nothing, with none
bool ShareByWork(const CityBuildingsComponent& City, int64_t Amount,
                 std::vector<int64_t>* Into) {
  std::vector<int64_t> Work(City.Buildings.size(), 0);
  int64_t Total = 0;
  for (std::size_t i = 0; i < Work.size() && i < Into->size(); ++i) {
    const BuildingSpec& Building = City.Buildings[i];
    if (Building.Construction <= 0) continue;
    Work[i] = int64_t{City.Levels[i]} * Building.Construction *
              Building.StaffPerLevel();
    Total += Work[i];
  }
  if (Total <= 0) return false;
  int64_t Left = Amount;
  int64_t Weighed = Total;
  for (std::size_t i = 0; i < Work.size() && i < Into->size(); ++i) {
    if (Work[i] <= 0) continue;
    const int64_t Part = Weighed == Work[i] ? Left : Left * Work[i] / Weighed;
    (*Into)[i] += Part;
    Left -= Part;
    Weighed -= Work[i];
  }
  return true;
}

// the part of City's escrow that Built construction earns its builders,
// shared among them in Into
void PayBuilt(CityBuildingsComponent* City, int64_t Built,
              std::vector<int64_t>* Into) {
  if (City->Escrow <= 0) return;
  const int64_t Done = std::min(Built, City->Unbuilt);
  // the last of the work earns what is left
  const int64_t Fee =
      Done >= City->Unbuilt
          ? City->Escrow
          : City->Escrow / City->Unbuilt * Done +
                City->Escrow % City->Unbuilt * Done / City->Unbuilt;
  if (Fee <= 0 || !ShareByWork(*City, Fee, Into)) return;
  City->Escrow -= Fee;
  City->Unbuilt -= Done;
}
}  // namespace

void PayConstructors(CityBuildingsComponent* City, int64_t Coins,
                     int32_t Points) {
  if (Coins <= 0) return;
  std::vector<int64_t> Probe(City->Buildings.size(), 0);
  if (!ShareByWork(*City, 0, &Probe)) return;
  City->Escrow += Coins * kMoneyPerCoin;
  City->Unbuilt += int64_t{std::max(Points, 0)} * kWorkPerUnit;
}

bool FundLevel(CityBuildingsComponent* City, std::size_t i,
               const Stake& Funder) {
  if (i >= City->Buildings.size()) return false;
  const int64_t Queued =
      std::count_if(City->Queue.begin(), City->Queue.end(),
                    [i](const QueuedLevel& Level) {
                      return Level.Building == static_cast<int32_t>(i);
                    });
  if (City->Levels[i] + Queued >= City->MaxLevels[i]) return false;
  City->Queue.push_back(
      {static_cast<int32_t>(i), {Funder}, City->NextTicket++});
  return true;
}

bool OpenLevel(CityBuildingsComponent* City, std::size_t i) {
  if (i >= City->Buildings.size()) return false;
  const int64_t Waiting =
      std::count_if(City->Queue.begin(), City->Queue.end(),
                    [i](const QueuedLevel& Level) {
                      return Level.Building == static_cast<int32_t>(i);
                    }) +
      std::count(City->Open.begin(), City->Open.end(),
                 static_cast<int32_t>(i));
  if (City->Levels[i] + Waiting >= City->MaxLevels[i]) return false;
  City->Open.push_back(static_cast<int32_t>(i));
  return true;
}

void BuildQueuedLevel(CityBuildingsComponent* City) {
  if (City->Queue.empty()) {
    City->QueueDone = 0;
    City->Built = 0;
    return;
  }
  City->QueueDone += City->Built;
  City->Built = 0;
  const QueuedLevel& Next = City->Queue.front();
  const std::size_t i = static_cast<std::size_t>(Next.Building);
  if (City->QueueDone <
      int64_t{std::max(City->Buildings[i].Points, 0)} * kWorkPerUnit) {
    return;
  }
  City->Levels[i] = std::min(City->Levels[i] + 1, City->MaxLevels[i]);
  for (const Stake& Funder : Next.Funders) AddStake(&City->Owners[i], Funder);
  City->Queue.erase(City->Queue.begin());
  City->QueueDone = 0;
}

// Dividends gains what each class of Home is paid
int64_t PayOwners(entt::registry* Registry, const std::vector<Stake>& Owners,
                  int64_t Profit, entt::entity Home,
                  std::array<int64_t, kSocialClassCount>* Dividends) {
  int64_t Total = 0;
  for (const Stake& Each : Owners) Total += std::max<int64_t>(Each.Paid, 0);
  if (Total <= 0) return Profit;
  int64_t State = Profit;
  for (const Stake& Each : Owners) {
    if (Each.IsState() || Each.Paid <= 0) continue;
    auto* People = Registry->valid(Each.City)
                       ? Registry->try_get<CityPopulationComponent>(Each.City)
                       : nullptr;
    if (People == nullptr || Each.Class < 0 ||
        static_cast<std::size_t>(Each.Class) >= kSocialClassCount) {
      continue;
    }
    // shares of a large profit, worked out without overflowing
    const int64_t Part = Profit / Total * Each.Paid +
                         Profit % Total * Each.Paid / Total;
    int64_t& Savings = People->Savings[Each.Class];
    Savings = std::max<int64_t>(Savings + Part, 0);
    if (Dividends != nullptr && Each.City == Home) {
      (*Dividends)[Each.Class] += Part;
    }
    State -= Part;
  }
  return State;
}

bool Pays(const CityBuildingsComponent& City, std::size_t i,
          const ClassCounts& Wages) {
  const BuildingSpec& Building = City.Buildings[i];
  if (Building.IsService()) return true;
  int64_t Bill = 0;
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    Bill += int64_t{std::max(Building.Staff[c], 0)} * std::max(Wages[c], 0);
  }
  return Bill == 0 || City.Worth[i] * Building.StaffPerLevel() >= Bill;
}

void AdjustStaffing(CityBuildingsComponent* City, const ClassCounts& Wages) {
  City->Staffing.resize(City->Buildings.size(), 100);
  for (std::size_t i = 0; i < City->Buildings.size(); ++i) {
    const int32_t Step = Pays(*City, i, Wages) ? kStaffingStep : -kStaffingStep;
    City->Staffing[i] =
        std::clamp(City->Staffing[i] + Step, int32_t{0}, int32_t{100});
  }
}

void FillBuildings(CityBuildingsComponent* City, const ClassCounts& Heads) {
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    City->Idle[c] = std::max(Heads[c], int32_t{0});
  }
  City->Security = 0;
  std::fill(City->Filled.begin(), City->Filled.end(), 0);
  std::fill(City->Staffed.begin(), City->Staffed.end(), ClassCounts{});
  for (const int32_t i : City->Order) {
    if (City->Buildings[i].Construction > 0 && !City->Constructing) continue;
    for (std::size_t c = 0; c < kSocialClassCount; ++c) {
      const int32_t Hired = std::min(City->Idle[c], City->Wanted(i, c));
      City->Idle[c] -= Hired;
      City->Staffed[i][c] = Hired;
      City->Filled[i] += Hired;
    }
    City->Security += City->Filled[i] * City->Buildings[i].Security;
  }
}

void DriftWages(CityPopulationComponent* People,
                const CityBuildingsComponent& City, int32_t Ticks) {
  People->TicksToDrift -= Ticks;
  if (People->TicksToDrift > 0) return;
  People->TicksToDrift = kTicksPerWork;
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    // places wanted but unfilled at buildings that pay, and places at those
    // that would at a lower wage: whose work is worth something
    int64_t Open = 0;
    int64_t Cheaper = 0;
    for (std::size_t i = 0; i < City.Buildings.size(); ++i) {
      if (Pays(City, i, People->Wages)) {
        Open += City.Wanted(i, c) - City.Staffed[i][c];
      } else if (City.Worth[i] > 0) {
        Cheaper += City.Places(i, c);
      }
    }
    int32_t& Wage = People->Wages[c];
    const int64_t Step =
        std::max<int64_t>(int64_t{Wage} * kWageDriftPercent / 100, 1);
    if (Cheaper > 0 &&
        int64_t{City.Idle[c]} * 100 >
            int64_t{std::max(People->Heads[c], 0)} * kIdleSlackPercent) {
      Wage = static_cast<int32_t>(std::max<int64_t>(Wage - Step, 1));
    } else if (Open > 0) {
      Wage = Saturated(Wage + Step);
    }
  }
}

void RankBuildings(CityBuildingsComponent* City, const ResourceCounts& Prices) {
  std::vector<int64_t> Worth(City->Buildings.size(), 0);
  for (std::size_t i = 0; i < City->Buildings.size(); ++i) {
    const BuildingSpec& Building = City->Buildings[i];
    for (std::size_t r = 0; r < Prices.size(); ++r) {
      const int64_t Made =
          r < Building.PerMinute.size() ? Building.PerMinute[r] : 0;
      const int64_t Used =
          (r < Building.Inputs.size() ? Building.Inputs[r] : 0) +
          (r < Building.Upkeep.size() ? Building.Upkeep[r] : 0);
      Worth[i] += (Made - Used) * Prices[r];
    }
    if (i < City->TradeWorth.size()) Worth[i] += City->TradeWorth[i];
  }
  City->Order.resize(City->Buildings.size());
  for (std::size_t i = 0; i < City->Order.size(); ++i) {
    City->Order[i] = static_cast<int32_t>(i);
  }
  std::stable_sort(City->Order.begin(), City->Order.end(),
                   [&Worth](int32_t A, int32_t B) {
                     return Worth[A] > Worth[B];
                   });
  City->Worth = std::move(Worth);
}

namespace {
using Amounts = std::vector<int64_t>;

// Rate a minute from Workers for each of Count goods, never below none
Amounts Times(const ResourceCounts& Rate, int32_t Workers, std::size_t Count) {
  Amounts Out(Count, 0);
  for (std::size_t r = 0; r < Count && r < Rate.size(); ++r) {
    Out[r] = int64_t{Workers} * std::max(Rate[r], int32_t{0});
  }
  return Out;
}

constexpr int64_t kWhole = kWholeShare;
// a substitute's weight is this over its price
constexpr int64_t kPriceWeight = 1000000;

// Amount's Share of kWhole
Amounts Scaled(Amounts Amount, int64_t Share) {
  for (int64_t& Each : Amount) Each = Each * Share / kWhole;
  return Amount;
}

}  // namespace

void WorkBuildings(entt::registry* Registry) {
  static const int32_t kTicksBetweenRanks =
      static_cast<int32_t>(std::lround(kSecondsBetweenRanks / kSimTickSeconds));
  static const int32_t kTicksToDecay =
      static_cast<int32_t>(std::lround(kSecondsToDecay / kSimTickSeconds));
  std::vector<entt::entity> Worked;
  for (auto [Entity, Buildings, People, Stock] :
       Registry
           ->view<CityBuildingsComponent, CityPopulationComponent,
                  CityStockComponent>()
           .each()) {
    if (--Buildings.TicksToWork > 0) continue;
    // a turn covers every tick since the last
    const int32_t Ticks = std::max(Buildings.WorkEvery, 1);
    Buildings.TicksToWork = Ticks;
    Worked.push_back(Entity);
    Buildings.TicksToRank -= Ticks;
    if (Buildings.TicksToRank <= 0) {
      RankBuildings(&Buildings, Stock.Prices);
      AdjustStaffing(&Buildings, People.Wages);
      Buildings.TicksToRank = kTicksBetweenRanks;
    }
    const auto* Projects = Registry->try_get<CityProjectsComponent>(Entity);
    const auto* Roads = Registry->try_get<CityRoadsComponent>(Entity);
    Buildings.Constructing =
        (Projects != nullptr &&
         (Projects->Active >= 0 || !Projects->Queued.empty())) ||
        !Buildings.Queue.empty() ||
        (Roads != nullptr && !Roads->Orders.empty());
    FillBuildings(&Buildings, People.Heads);
    const std::size_t Count = Stock.Goods.size();
    // the share of Wanted, out of kWhole, that the stock holds on top of
    // what is used up already, and the good it holds least of: all of it,
    // and none, when nothing is short
    const auto Scarcest = [&Stock](const Amounts& Wanted) {
      int64_t Share = kWhole;
      int32_t Good = kNoGood;
      for (std::size_t r = 0; r < Wanted.size(); ++r) {
        if (Wanted[r] <= 0) continue;
        const int64_t Left = std::max<int64_t>(
            int64_t{Stock.Stock[r]} * kWorkPerUnit - Stock.Used[r], 0);
        if (Left * kWhole / Wanted[r] < Share) {
          Share = Left * kWhole / Wanted[r];
          Good = static_cast<int32_t>(r);
        }
      }
      return std::pair{Share, Good};
    };
    const auto Covers = [&Scarcest](const Amounts& Wanted) {
      return Scarcest(Wanted).first;
    };
    // takes Wanted from the stock, and returns what it was worth at the
    // market's prices, in kMoneyPerCoin a coin
    const auto Take = [&Stock](const Amounts& Wanted) {
      int64_t Worth = 0;
      for (std::size_t r = 0; r < Wanted.size(); ++r) {
        Stock.Used[r] += Wanted[r];
        if (r < Stock.Prices.size()) Worth += Wanted[r] * Stock.Prices[r];
      }
      return Worth;
    };
    // what the turn's work paid each class, and made its owner
    std::array<int64_t, kSocialClassCount> Pay{};
    int64_t Profits = 0;
    std::array<int64_t, kSocialClassCount> Dividends{};
    Amounts Supply(Count, 0);
    Amounts Demand(Count, 0);
    Buildings.Output.assign(Buildings.Buildings.size(), kWholeShare);
    Buildings.ShortOf.assign(Buildings.Buildings.size(), kNoGood);
    std::fill(Buildings.Profit.begin(), Buildings.Profit.end(), 0);
    std::fill(Buildings.Revenue.begin(), Buildings.Revenue.end(), 0);
    Buildings.Dividend.assign(Buildings.Buildings.size(), {});
    // pays building i's owners Amount, noting what that gave the classes here
    const auto PayStakes = [&](std::size_t i, int64_t Amount) {
      const auto Before = Dividends;
      const int64_t Rest =
          PayOwners(Registry, Buildings.Owners[i], Amount, Entity, &Dividends);
      for (std::size_t c = 0; c < kSocialClassCount; ++c) {
        Buildings.Dividend[i][c] += Dividends[c] - Before[c];
      }
      return Rest;
    };
    Buildings.Spent.assign(Buildings.Buildings.size(), {});
    // the construction this turn made, and what making it cost
    int64_t BuiltTurn = 0;
    int64_t BuildBill = 0;
    for (std::size_t i = 0; i < Buildings.Buildings.size(); ++i) {
      if (Buildings.Filled[i] <= 0) continue;
      const BuildingSpec& Building = Buildings.Buildings[i];
      // what the turn's ticks use up, as if each worker worked them all
      const int32_t Turns = Buildings.Filled[i] * Ticks;
      const Amounts Inputs = Times(Building.Inputs, Turns, Count);
      const Amounts Upkeep = Times(Building.Upkeep, Turns, Count);
      for (std::size_t r = 0; r < Count; ++r) {
        Demand[r] += (Inputs[r] + Upkeep[r]) / Ticks;
      }
      const auto [Kept, Worn] = Scarcest(Upkeep);
      const int64_t Pace = (Buildings.WithoutUpkeep * kWhole +
                            (100 - Buildings.WithoutUpkeep) * Kept) /
                           100;
      const Amounts Using = Scaled(Inputs, Pace);
      const auto [Working, Used] = Scarcest(Using);
      // what holds it back most: a missing input stops more than worn
      // upkeep slows
      Buildings.Output[i] = static_cast<int32_t>(Pace * Working / kWhole);
      Buildings.ShortOf[i] = Used != kNoGood ? Used : Worn;
      const Amounts Made = Scaled(
          Scaled(Times(Building.PerMinute, Turns, Count), Pace), Working);
      int64_t Sold = 0;
      for (std::size_t r = 0; r < Count; ++r) {
        Supply[r] += Made[r] / Ticks;
        Stock.Progress[r] += Made[r];
        if (r < Stock.Prices.size()) Sold += Made[r] * Stock.Prices[r];
      }
      Buildings.Revenue[i] = Sold / Ticks;
      BuildingCosts& Spent = Buildings.Spent[i];
      const Amounts Taken = Scaled(Using, Working);
      Spent.Inputs = Take(Taken);
      Spent.Goods.assign(Count, 0);
      for (std::size_t r = 0; r < Count && r < Stock.Prices.size(); ++r) {
        Spent.Goods[r] = Taken[r] * Stock.Prices[r] / Ticks;
      }
      int64_t Profit = Sold - Spent.Inputs;
      const int64_t Gain = int64_t{std::max(Building.Construction, 0)} * Turns *
                           Pace / kWhole * Working / kWhole;
      Buildings.Built += Gain;
      BuiltTurn += Gain;
      // worn while working, as far as what is left covers it
      const Amounts Wearing = Scaled(Upkeep, Working);
      Spent.Upkeep = Take(Scaled(Wearing, Covers(Wearing)));
      Profit -= Spent.Upkeep;
      for (std::size_t c = 0; c < kSocialClassCount; ++c) {
        const int64_t Paid = int64_t{Buildings.Staffed[i][c]} *
                             std::max(People.Wages[c], 0) * Ticks;
        Pay[c] += Paid;
        Spent.Wages += Paid;
        Profit -= Paid;
      }
      if (Gain > 0) BuildBill += Spent.Inputs + Spent.Upkeep + Spent.Wages;
      Spent.Inputs /= Ticks;
      Spent.Upkeep /= Ticks;
      Spent.Wages /= Ticks;
      Buildings.Profit[i] = Profit / Ticks;
      Profits += PayStakes(i, Profit);
    }
    // a village's idle peasants work its land, up to its food slots, and are
    // paid what they make. it builds its queued levels itself, for nothing
    if (const auto* Village = Registry->try_get<VillageComponent>(Entity)) {
      if (!Buildings.Queue.empty()) {
        Buildings.Built +=
            int64_t{std::max(Village->Spec.Construction, 0)} * Ticks;
      }
      constexpr auto kLand = static_cast<std::size_t>(SocialClass::Peasants);
      const int32_t Farmers = std::clamp(Buildings.Idle[kLand], int32_t{0},
                                         Village->Spec.FoodSlots);
      // working the land is a job
      Buildings.Idle[kLand] -= Farmers;
      const Amounts Made = Times(Village->Spec.Food, Farmers * Ticks, Count);
      for (std::size_t r = 0; r < Count; ++r) {
        Supply[r] += Made[r] / Ticks;
        Stock.Progress[r] += Made[r];
        if (r < Stock.Prices.size()) Pay[kLand] += Made[r] * Stock.Prices[r];
      }
    }
    if (BuiltTurn > 0) {
      Buildings.PointCost =
          (BuildBill * kWorkPerUnit + BuiltTurn - 1) / BuiltTurn;
    }
    // what its caravans brought in, or cost, since its last turn joins what
    // is still to be paid, and a minute's share of it is paid out. the
    // builders are paid the fees their work has earned
    std::vector<int64_t> Fees(Buildings.Traded.size(), 0);
    PayBuilt(&Buildings, BuiltTurn, &Fees);
    Buildings.Stream.resize(Buildings.Traded.size(), 0);
    for (std::size_t i = 0; i < Buildings.Traded.size(); ++i) {
      Buildings.Stream[i] += Buildings.Traded[i];
      Buildings.Traded[i] = 0;
      const int64_t Share = PerMinuteShare(Buildings.Stream[i], 100, Ticks);
      const int64_t Pays = Fees[i] + Share;
      Buildings.Stream[i] -= Share;
      if (Pays == 0) continue;
      Buildings.Profit[i] += Pays / Ticks;
      Profits += PayStakes(i, Pays);
    }
    // a building with levels that can't pay its workers falls into
    // disrepair, a level at a time
    for (std::size_t i = 0; i < Buildings.Buildings.size(); ++i) {
      int32_t& Losing = Buildings.Losing[i];
      if (Buildings.Levels[i] <= 0 || Pays(Buildings, i, People.Wages)) {
        Losing = 0;
      } else if ((Losing += Ticks) >= kTicksToDecay) {
        --Buildings.Levels[i];
        Losing = 0;
      }
    }

    // then each class buys down its strata from what the buildings leave,
    // as far as its savings go: each need spread over its substitutes, and a
    // stratum it can't wholly afford the last it buys. each good is shared
    // among the classes by what each buys of it
    std::array<Amounts, kSocialClassCount> Wants;
    // each stratum's goods as chosen, need by need, before what it could
    // afford of them
    std::array<std::array<std::vector<Amounts>, kStrataCount>,
               kSocialClassCount>
        Chosen;
    std::array<std::array<int64_t, kStrataCount>, kSocialClassCount> Afford{};
    Amounts Wanted(Count, 0);
    for (std::size_t c = 0; c < kSocialClassCount; ++c) {
      Wants[c].assign(Count, 0);
      int64_t Budget = std::max<int64_t>(People.Savings[c], 0);
      // past its basics, it spends no more than kSpendPercent a minute of
      // what it has saved
      const int64_t Spare = PerMinuteShare(Budget, kSpendPercent, Ticks);
      const int64_t Heads = std::max(People.Heads[c], 0);
      for (std::size_t s = 0; s < kStrataCount; ++s) {
        if (s == 1) Budget = std::min(Budget, Spare);
        Amounts Stratum(Count, 0);
        Chosen[c][s].clear();
        int64_t Cost = 0;
        for (const NeedSpec& Need : People.Needs[c][s]) {
          Amounts& Parts = Chosen[c][s].emplace_back(Count, 0);
          // spread over its substitutes by the inverse of their prices, so
          // the cheaper take more but none is dropped all at once
          std::vector<std::pair<int32_t, int64_t>> Weights;
          int64_t Total = 0;
          for (const int32_t Good : Need.Goods) {
            if (Good < 0 || static_cast<std::size_t>(Good) >= Count) continue;
            const int64_t Weight =
                kPriceWeight / std::max<int64_t>(Stock.Prices[Good], 1);
            Weights.emplace_back(Good, Weight);
            Total += Weight;
          }
          int64_t Left = int64_t{std::max(Need.Amount, 0)} * Heads * Ticks;
          for (std::size_t g = 0; g < Weights.size(); ++g) {
            const auto [Good, Weight] = Weights[g];
            const int64_t Part = g + 1 == Weights.size()
                                     ? Left
                                     : Left * Weight / Total;
            Left -= Part;
            Total -= Weight;
            Parts[Good] += Part;
            Stratum[Good] += Part;
            Cost += Part * Stock.Prices[Good];
          }
        }
        Afford[c][s] = Cost <= Budget ? kWhole : Budget * kWhole / Cost;
        Budget -= Cost * Afford[c][s] / kWhole;
        const Amounts Buying = Scaled(Stratum, Afford[c][s]);
        for (std::size_t r = 0; r < Count; ++r) Wants[c][r] += Buying[r];
        if (Afford[c][s] < kWhole) break;
      }
      for (std::size_t r = 0; r < Count; ++r) Wanted[r] += Wants[c][r];
    }
    std::vector<int64_t> Shares(Count, kWhole);
    for (std::size_t r = 0; r < Count; ++r) {
      Amounts One(Count, 0);
      One[r] = Wanted[r];
      Shares[r] = Covers(One);
      Demand[r] += Wanted[r] / Ticks;
    }
    for (std::size_t c = 0; c < kSocialClassCount; ++c) {
      Amounts Got(Count, 0);
      for (std::size_t r = 0; r < Count; ++r) {
        Got[r] = Wants[c][r] * Shares[r] / kWhole;
      }
      People.Savings[c] =
          std::max<int64_t>(People.Savings[c] - Take(Got), 0);
      // how much of each stratum it got: what it could afford, less what
      // the stock was short of, of the need it got least of. a need is met
      // by all its substitutes together, so one running out costs only its
      // part. the basic good it went shortest of, in that need, or the first
      // it couldn't afford, is what it lacks
      People.Living[c] = 0;
      for (std::size_t s = 0; s < kStrataCount; ++s) {
        int64_t Met = Afford[c][s];
        int32_t Short = kNoGood;
        for (const Amounts& Parts : Chosen[c][s]) {
          int64_t Whole = 0;
          int64_t Covered = 0;
          int32_t Shortest = kNoGood;
          for (std::size_t r = 0; r < Count; ++r) {
            if (Parts[r] <= 0) continue;
            Whole += Parts[r];
            Covered += Parts[r] * Shares[r] / kWhole;
            if (Shortest == kNoGood || Shares[r] < Shares[Shortest]) {
              Shortest = static_cast<int32_t>(r);
            }
          }
          if (Whole <= 0) continue;
          const int64_t Got = Afford[c][s] * Covered / Whole;
          if (Got < Met || (Short == kNoGood && Met < kWhole)) {
            Met = std::min(Met, Got);
            Short = Shortest;
          }
        }
        People.Living[c] += static_cast<int32_t>(Met);
        if (s == 0) {
          People.Met[c] = static_cast<int32_t>(Met);
          People.Lacking[c] = Short;
        }
      }
    }
    // each class saves its pay, less its owner's taxes
    int64_t Taxes = 0;
    for (std::size_t c = 0; c < kSocialClassCount; ++c) {
      const int64_t Tax =
          Pay[c] * std::clamp(People.Taxes[c], int32_t{0}, int32_t{100}) / 100;
      People.Savings[c] += Pay[c] - Tax;
      Buildings.WagesTaken[c] = Pay[c] - Tax;
      Taxes += Tax;
      // in kMoneyPerCoin a coin a turn, which is hundredths a minute a tick.
      // what it owns of the city's buildings pays it too, or costs it
      People.Income[c] = Saturated(
          (Pay[c] - Tax + Dividends[c]) / Ticks /
          std::max<int64_t>(People.Heads[c], 1));
    }
    Stock.Taxes = Saturated(Taxes / Ticks);
    DriftWages(&People, Buildings, Ticks);
    // a road to lay wants a minute's stone, so its market keeps some by
    const auto* Laying = Registry->try_get<CityRoadsComponent>(Entity);
    for (std::size_t r = 0; Laying != nullptr && !Laying->Orders.empty() &&
                            r < Stock.Goods.size();
         ++r) {
      if (Stock.Goods[r].Key == Laying->Spec.Good) {
        Demand[r] += int64_t{Laying->Spec.Units} * 100;
      }
    }
    const auto* Owner = Registry->try_get<OwnershipComponent>(Entity);
    for (std::size_t r = 0; r < Count; ++r) {
      const int64_t Gone = Stock.Used[r] / kWorkPerUnit;
      Stock.Used[r] %= kWorkPerUnit;
      const int64_t Made = Stock.Progress[r] / kWorkPerUnit;
      Stock.Progress[r] %= kWorkPerUnit;
      Stock.Stock[r] = Saturated(int64_t{Stock.Stock[r]} - Gone + Made);
      Stock.Supply[r] = Saturated(Supply[r]);
      Stock.Demand[r] = Saturated(Demand[r]);
    }

    // a loss too, so not Saturated, which stops at none
    Stock.Earned = static_cast<int32_t>(
        std::clamp<int64_t>((Taxes + Profits) / Ticks,
                            std::numeric_limits<int32_t>::min(),
                            std::numeric_limits<int32_t>::max()));
    // an owned city pays its owner its taxes and its buildings' profits, or
    // takes their losses, a coin at a time
    if (Owner == nullptr) continue;
    Stock.Earning += Taxes + Profits;
    const int64_t Paid = Stock.Earning / kMoneyPerCoin;
    Stock.Earning %= kMoneyPerCoin;
    if (Paid != 0) AddMoney(Registry, Owner->PlayerID, Paid);
  }
  TradeMarkets(Registry, &Worked);
  InvestPools(Registry, &Worked);
}

namespace {
// what Holder's stake in building i of City is worth, in whole coins
int64_t StakePrice(const CityBuildingsComponent& City, std::size_t i,
                   const Stake& Holder) {
  static const int64_t kTicksPerMinute =
      static_cast<int64_t>(std::lround(60.f / kSimTickSeconds));
  int64_t Total = 0;
  for (const Stake& Each : City.Owners[i]) {
    Total += std::max<int64_t>(Each.Paid, 0);
  }
  const int64_t Paid = std::max<int64_t>(Holder.Paid, 0);
  if (Total <= 0) return Paid;
  const int64_t Profit = std::max<int64_t>(City.Profit[i], 0) *
                         kTicksPerMinute * kSharePriceMinutes / kMoneyPerCoin;
  return Paid + Profit * Paid / Total;
}
}  // namespace

int64_t BuyOutPrice(const CityBuildingsComponent& City, std::size_t i) {
  int64_t Price = 0;
  if (i >= City.Owners.size()) return Price;
  for (const Stake& Each : City.Owners[i]) {
    if (!Each.IsState()) Price += StakePrice(City, i, Each);
  }
  return Price;
}

void BuyOut(entt::registry* Registry, CityBuildingsComponent* City,
            std::size_t i) {
  if (i >= City->Owners.size()) return;
  std::vector<Stake> Owners = City->Owners[i];
  Stake State;
  for (const Stake& Each : Owners) {
    State.Paid += Each.Paid;
    if (Each.IsState() || !Registry->valid(Each.City)) continue;
    auto* People = Registry->try_get<CityPopulationComponent>(Each.City);
    if (People != nullptr && Each.Class >= 0 &&
        static_cast<std::size_t>(Each.Class) < kSocialClassCount) {
      People->Savings[Each.Class] += StakePrice(*City, i, Each) * kMoneyPerCoin;
    }
  }
  City->Owners[i] = {State};
}

ClassCounts Unplaced(const CityBuildingsComponent& City,
                     const ClassCounts& Heads) {
  std::array<int64_t, kSocialClassCount> Left{};
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    Left[c] = std::max(Heads[c], int32_t{0});
    for (std::size_t i = 0; i < City.Buildings.size(); ++i) {
      Left[c] -= City.Places(i, c);
    }
    for (const QueuedLevel& Level : City.Queue) {
      Left[c] -= std::max(City.Buildings[Level.Building].Staff[c], int32_t{0});
    }
  }
  ClassCounts Out{};
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    Out[c] = Saturated(Left[c]);
  }
  return Out;
}

int32_t BestInvestment(const CityBuildingsComponent& City,
                       const ClassCounts& Wages, const ClassCounts& Heads,
                       const CityStockComponent* Stock, int64_t* Return) {
  const ClassCounts Free = Unplaced(City, Heads);
  int32_t Best = -1;
  int64_t BestReturn = 0;
  for (std::size_t i = 0; i < City.Buildings.size(); ++i) {
    const BuildingSpec& Building = City.Buildings[i];
    const int64_t Queued = std::count_if(
        City.Queue.begin(), City.Queue.end(), [i](const QueuedLevel& Level) {
          return Level.Building == static_cast<int32_t>(i);
        });
    bool Staffed = true;
    for (std::size_t c = 0; c < kSocialClassCount; ++c) {
      Staffed = Staffed && Building.Staff[c] <= Free[c];
    }
    // the state's opening of one overrides what would leave it part empty
    const bool Opened = std::count(City.Open.begin(), City.Open.end(),
                                   static_cast<int32_t>(i)) > 0;
    // more of a building that already stands part empty would stand empty
    const bool Full =
        i >= City.Filled.size() || City.Filled[i] >= City.Places(i);
    if (Building.Cost <= 0 || Building.IsService() ||
        !(Opened || (Staffed && Full)) ||
        City.Levels[i] + Queued >= City.MaxLevels[i]) {
      continue;
    }
    int64_t Earns = City.Worth[i] * Building.StaffPerLevel();
    for (std::size_t c = 0; c < kSocialClassCount; ++c) {
      Earns -= int64_t{std::max(Building.Staff[c], 0)} * std::max(Wages[c], 0);
    }
    bool Short = false;
    bool Starved = false;
    for (std::size_t r = 0; Stock != nullptr && r < Stock->Demand.size() &&
                            r < Stock->Supply.size();
         ++r) {
      const bool Wanting = Stock->Demand[r] > Stock->Supply[r];
      Short |= r < Building.PerMinute.size() && Building.PerMinute[r] > 0 &&
               Wanting;
      Starved |= r < Building.Inputs.size() && Building.Inputs[r] > 0 &&
                 Wanting;
    }
    if (Starved) continue;
    if (Short && Earns > 0) Earns += Earns * kShortBonus / 100;
    const int64_t Earned =
        Earns * kWhole /
        ConstructionPrice(City, Building.Points, Building.Cost);
    if (Earned > BestReturn) {
      Best = static_cast<int32_t>(i);
      BestReturn = Earned;
    }
  }
  if (Return != nullptr) *Return = BestReturn;
  return Best;
}

void InvestSavings(const std::vector<InvestingCity>& Cities, int32_t Ticks) {
  // nothing is put by while no level is worth building, so savings aren't
  // locked away from what their classes need. a city builds one pool level
  // at a time
  const InvestingCity* Target = nullptr;
  int32_t Best = -1;
  int64_t BestReturn = 0;
  for (const InvestingCity& Each : Cities) {
    if (!Each.City->Queue.empty()) continue;
    int64_t Return = 0;
    const int32_t Level = BestInvestment(*Each.City, Each.People->Wages,
                                         Each.People->Heads, Each.Stock,
                                         &Return);
    if (Level >= 0 && Return > BestReturn) {
      Target = &Each;
      Best = Level;
      BestReturn = Return;
    }
  }
  if (Target == nullptr) return;
  int64_t Total = 0;
  for (const InvestingCity& Each : Cities) {
    for (std::size_t c = 0; c < kSocialClassCount; ++c) {
      const int64_t Put = PerMinuteShare(
          std::max<int64_t>(Each.People->Savings[c], 0),
          std::clamp(Each.People->Invests[c], int32_t{0}, int32_t{100}),
          Ticks);
      Each.People->Savings[c] -= Put;
      Each.City->Pool[c] += Put;
      Total += Each.City->Pool[c];
    }
  }
  const BuildingSpec& Wanted = Target->City->Buildings[Best];
  const int64_t Cost =
      ConstructionPrice(*Target->City, Wanted.Points, Wanted.Cost);
  if (Total / kMoneyPerCoin < Cost) return;
  // each class's share of the cost by what it put in
  std::vector<Stake> Funders;
  int64_t Left = Cost;
  int64_t Weighed = Total;
  for (const InvestingCity& Each : Cities) {
    for (std::size_t c = 0; c < kSocialClassCount; ++c) {
      int64_t& Pool = Each.City->Pool[c];
      if (Pool <= 0) continue;
      // the last pays what is left, as far as it has put in
      const int64_t Paid =
          Weighed == Pool
              ? std::min(Left, Pool / kMoneyPerCoin)
              : Cost * (Pool / kMoneyPerCoin) /
                    std::max<int64_t>(Total / kMoneyPerCoin, 1);
      Weighed -= Pool;
      Left -= Paid;
      Pool -= Paid * kMoneyPerCoin;
      if (Paid > 0) {
        Funders.push_back({Each.Entity, static_cast<int32_t>(c), Paid});
      }
    }
  }
  Target->City->Queue.push_back(
      {Best, std::move(Funders), Target->City->NextTicket++});
  auto& Open = Target->City->Open;
  const auto Offer = std::find(Open.begin(), Open.end(), Best);
  if (Offer != Open.end()) Open.erase(Offer);
  PayConstructors(Target->City, Cost, Wanted.Points);
}

void InvestPools(entt::registry* Registry,
                 const std::vector<entt::entity>* Due) {
  std::map<int32_t, std::vector<InvestingCity>> Owned;
  std::vector<std::vector<InvestingCity>> Pools;
  for (auto [Entity, City, People, Stock] :
       Registry
           ->view<CityBuildingsComponent, CityPopulationComponent,
                  CityStockComponent>()
           .each()) {
    const InvestingCity Each{Entity, &City, &People, &Stock};
    const auto* Owner = Registry->try_get<OwnershipComponent>(Entity);
    if (Owner == nullptr) {
      Pools.push_back({Each});
    } else {
      Owned[Owner->PlayerID].push_back(Each);
    }
  }
  for (auto& [Player, Pool] : Owned) Pools.push_back(std::move(Pool));
  for (const std::vector<InvestingCity>& Pool : Pools) {
    if (Due != nullptr && std::find(Due->begin(), Due->end(),
                                    Pool.front().Entity) == Due->end()) {
      continue;
    }
    InvestSavings(Pool, std::max(Pool.front().City->WorkEvery, 1));
  }
}

void StaggerWork(CityBuildingsComponent* City, entt::entity Entity) {
  City->WorkEvery = kTicksPerWork;
  City->TicksToWork =
      static_cast<int32_t>(entt::to_integral(Entity) % kTicksPerWork) + 1;
}

void TradeMarkets(entt::registry* Registry,
                  const std::vector<entt::entity>* Due) {
  auto Cities = Registry->view<CityStockComponent, CityPopulationComponent>();
  for (const entt::entity City : Cities) {
    if (Due != nullptr &&
        std::find(Due->begin(), Due->end(), City) == Due->end()) {
      continue;
    }
    const bool Owned = Registry->all_of<OwnershipComponent>(City);
    auto& Stock = Cities.get<CityStockComponent>(City);
    for (std::size_t r = 0; r < Stock.Goods.size(); ++r) {
      Stock.Prices[r] = DriftPrice(
          Stock.Prices[r],
          MarketPrice(Stock.Goods[r].BasePrice, Stock.Supply[r],
                      Stock.Demand[r], Stock.Stock[r], Stock.Reserve));
      // an owned city lets go of what it keeps beyond kStockMinutes of
      // what it wants, or what it keeps back; any city of what it can't store
      const int64_t Kept =
          std::max(int64_t{Stock.Demand[r]} * kStockMinutes / 100,
                   int64_t{Stock.Reserve});
      int64_t Left = Stock.Stock[r];
      if (Owned) Left = std::min(Left, Kept);
      Stock.Stock[r] =
          static_cast<int32_t>(std::min(Left, int64_t{Stock.Storage}));
    }
  }
}

std::vector<CityProblem> FindProblems(
    const CityBuildingsComponent& Buildings,
    const CityPopulationComponent& People, const CityStockComponent& Stock,
    const std::vector<CityProblem>& Villages) {
  std::vector<CityProblem> Found = Villages;
  const auto NoneComing = [&Stock](int32_t Good) {
    const auto r = static_cast<std::size_t>(Good);
    return Good >= 0 && (r >= Stock.Inbound.size() || Stock.Inbound[r] <= 0);
  };
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    if (People.Heads[c] > 0 && People.Met[c] < kWholeShare) {
      Found.push_back({ProblemKind::Short, static_cast<int32_t>(c),
                       People.Lacking[c], People.Met[c] * 100 / kWholeShare,
                       NoneComing(People.Lacking[c])});
    }
  }
  for (std::size_t i = 0;
       i < Buildings.Output.size() && i < Buildings.Filled.size(); ++i) {
    if (Buildings.Filled[i] > 0 && Buildings.Output[i] < kWholeShare) {
      Found.push_back({ProblemKind::Slowed, static_cast<int32_t>(i),
                       Buildings.ShortOf[i],
                       Buildings.Output[i] * 100 / kWholeShare,
                       NoneComing(Buildings.ShortOf[i])});
    }
  }
  if (Stock.Storage != kNoStorageLimit) {
    for (std::size_t r = 0; r < Stock.Stock.size(); ++r) {
      if (Stock.Stock[r] > 0 && Stock.Stock[r] >= Stock.Storage) {
        Found.push_back({ProblemKind::StoreFull, -1, static_cast<int32_t>(r),
                         Stock.Stock[r]});
      }
    }
  }
  if (People.Capacity != kNoCapacity && People.Total() >= People.Capacity) {
    Found.push_back({ProblemKind::HousingFull});
  }
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    const bool HasJobs = std::any_of(
        Buildings.Buildings.begin(), Buildings.Buildings.end(),
        [c](const BuildingSpec& Building) { return Building.Staff[c] > 0; });
    if (HasJobs && Buildings.Idle[c] > 0) {
      Found.push_back({ProblemKind::Idle, static_cast<int32_t>(c), kNoGood,
                       Buildings.Idle[c]});
    }
  }
  // the worst first: a shortage nothing is bringing, the least met or done,
  // the most out of work
  std::stable_sort(Found.begin(), Found.end(),
                   [](const CityProblem& A, const CityProblem& B) {
                     if (A.Kind != B.Kind) return A.Kind < B.Kind;
                     if (A.NoneComing != B.NoneComing) return A.NoneComing;
                     if (A.Kind == ProblemKind::Idle) {
                       return A.Amount > B.Amount;
                     }
                     return (A.Kind == ProblemKind::Short ||
                             A.Kind == ProblemKind::Slowed) &&
                            A.Amount < B.Amount;
                   });
  // one line a cause: a good short however many classes and buildings lack
  // it, and one group of unemployed however many classes it spans
  std::vector<CityProblem> Distinct;
  for (const CityProblem& Problem : Found) {
    const auto Shortage = [](ProblemKind Kind) {
      return Kind == ProblemKind::Short || Kind == ProblemKind::Slowed;
    };
    const bool Repeated = std::any_of(
        Distinct.begin(), Distinct.end(), [&](const CityProblem& Other) {
          // each village a line of its own
          if (Problem.Kind == ProblemKind::VillageShort ||
              Problem.Kind == ProblemKind::VillageFull) {
            return Other.Kind == Problem.Kind &&
                   Other.Subject == Problem.Subject;
          }
          return Other.Good == Problem.Good &&
                 (Other.Kind == Problem.Kind ||
                  (Shortage(Other.Kind) && Shortage(Problem.Kind)));
        });
    if (!Repeated) Distinct.push_back(Problem);
  }
  if (Distinct.size() > kMaxProblems) Distinct.resize(kMaxProblems);
  return Distinct;
}
