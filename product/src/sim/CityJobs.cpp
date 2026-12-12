// Copyright (c) 2026 Henry Frodsham
#include "sim/CityJobs.h"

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
#include "sim/SimClock.h"
#include "sim/Treasury.h"

std::vector<int32_t> JobSlots(const JobsSpec& Spec, const BiomeCounts& Land) {
  const std::size_t Count = Spec.Jobs.size();
  std::vector<int32_t> Slots(Count, 0);
  int64_t Left = std::max(Spec.Slots, int32_t{0});
  for (std::size_t i = 0; i < Count; ++i) {
    Slots[i] = static_cast<int32_t>(
        std::min<int64_t>(std::max(Spec.Jobs[i].Fixed, int32_t{0}), Left));
    Left -= Slots[i];
  }

  // each job's weight over the land, in whole numbers so every simulation
  // shares the same slots out
  std::vector<int64_t> Weight(Count, 0);
  int64_t Total = 0;
  for (std::size_t i = 0; i < Count; ++i) {
    if (Spec.Jobs[i].Fixed > 0) continue;
    for (std::size_t b = 0; b < kBiomeCount; ++b) {
      Weight[i] += int64_t{std::max(Land[b], int32_t{0})} *
                   std::max(Spec.Jobs[i].Weights[b], int32_t{0});
    }
    Total += Weight[i];
  }
  if (Total == 0 || Left == 0) {
    return Slots;
  }
  std::vector<int64_t> Remainder(Count, 0);
  int64_t Given = 0;
  for (std::size_t i = 0; i < Count; ++i) {
    Slots[i] += static_cast<int32_t>(Left * Weight[i] / Total);
    Given += Left * Weight[i] / Total;
    Remainder[i] = Left * Weight[i] % Total;
  }
  for (; Given < Left; ++Given) {
    // the largest remainder still waiting, the earliest job on a tie
    std::size_t Best = 0;
    for (std::size_t i = 1; i < Count; ++i) {
      if (Remainder[i] > Remainder[Best]) Best = i;
    }
    ++Slots[Best];
    Remainder[Best] = -1;
  }
  return Slots;
}

namespace {
// Value within none and the most an int32_t holds
int32_t Saturated(int64_t Value) {
  return static_cast<int32_t>(
      std::clamp<int64_t>(Value, 0, std::numeric_limits<int32_t>::max()));
}
}  // namespace

CityJobsComponent StartingJobs(const JobsSpec& Spec, const BiomeCounts& Land) {
  CityJobsComponent City;
  City.Jobs = Spec.Jobs;
  City.Slots = JobSlots(Spec, Land);
  City.Filled.assign(City.Jobs.size(), 0);
  for (std::size_t i = 0; i < City.Jobs.size(); ++i) {
    City.Modes.push_back(City.Jobs[i].Mode);
    City.Order.push_back(static_cast<int32_t>(i));
  }
  City.WithoutUpkeep = std::clamp(Spec.WithoutUpkeep, int32_t{0}, int32_t{100});
  City.Land = Land;
  City.BaseSlots = std::max(Spec.Slots, int32_t{0});
  City.PerHundred = std::max(Spec.PerHundred, int32_t{0});
  City.SlotTotal = City.BaseSlots;
  return City;
}

void GrowJobs(CityJobsComponent* City, int32_t Heads) {
  const int32_t Total = Saturated(
      int64_t{City->BaseSlots} +
      int64_t{std::max(Heads, int32_t{0})} * City->PerHundred / 100);
  if (Total == City->SlotTotal) return;
  JobsSpec Spec;
  Spec.Slots = Total;
  Spec.Jobs = City->Jobs;
  City->Slots = JobSlots(Spec, City->Land);
  City->SlotTotal = Total;
}

void FillJobs(CityJobsComponent* City, const ClassCounts& Heads) {
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    City->Idle[c] = std::max(Heads[c], int32_t{0});
  }
  City->Security = 0;
  std::fill(City->Filled.begin(), City->Filled.end(), 0);
  const auto Fill = [City](std::size_t i) {
    const JobSpec& Job = City->Jobs[i];
    int32_t& Workers = City->Idle[static_cast<std::size_t>(Job.Class)];
    City->Filled[i] = std::min(Workers, std::max(City->Slots[i], 0));
    Workers -= City->Filled[i];
    City->Security += City->Filled[i] * Job.Security;
  };
  for (std::size_t i = 0; i < City->Jobs.size(); ++i) {
    if (City->Modes[i] == JobMode::First) Fill(i);
  }
  for (const int32_t i : City->Order) {
    if (City->Modes[i] == JobMode::Auto) Fill(i);
  }
}

void RankJobs(CityJobsComponent* City, const ResourceCounts& Prices) {
  std::vector<int64_t> Worth(City->Jobs.size(), 0);
  for (std::size_t i = 0; i < City->Jobs.size(); ++i) {
    const JobSpec& Job = City->Jobs[i];
    for (std::size_t r = 0; r < Prices.size(); ++r) {
      const int64_t Made = r < Job.PerMinute.size() ? Job.PerMinute[r] : 0;
      const int64_t Used = r < Job.Inputs.size() ? Job.Inputs[r] : 0;
      Worth[i] += (Made - Used) * Prices[r];
    }
  }
  City->Order.resize(City->Jobs.size());
  for (std::size_t i = 0; i < City->Order.size(); ++i) {
    City->Order[i] = static_cast<int32_t>(i);
  }
  std::stable_sort(City->Order.begin(), City->Order.end(),
                   [&Worth](int32_t A, int32_t B) {
                     return Worth[A] > Worth[B];
                   });
}

bool SetJobMode(CityJobsComponent* City, const std::string& Job,
                JobMode Mode) {
  if (Mode >= JobMode::Count) return false;
  for (std::size_t i = 0; i < City->Jobs.size(); ++i) {
    if (City->Jobs[i].Name != Job) continue;
    City->Modes[i] = Mode;
    return true;
  }
  return false;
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

// Amount's Share of kWhole
Amounts Scaled(Amounts Amount, int64_t Share) {
  for (int64_t& Each : Amount) Each = Each * Share / kWhole;
  return Amount;
}

}  // namespace

void WorkJobs(entt::registry* Registry) {
  // a unit is 100 hundredths a minute's worth of ticks
  static const int64_t kWorkPerUnit =
      int64_t{100} * std::lround(60.f / kSimTickSeconds);
  static const int32_t kTicksBetweenRanks =
      static_cast<int32_t>(std::lround(kSecondsBetweenRanks / kSimTickSeconds));
  std::vector<entt::entity> Worked;
  for (auto [Entity, Jobs, People, Stock] :
       Registry
           ->view<CityJobsComponent, CityPopulationComponent,
                  CityStockComponent>()
           .each()) {
    if (--Jobs.TicksToWork > 0) continue;
    // a turn covers every tick since the last
    const int32_t Ticks = std::max(Jobs.WorkEvery, 1);
    Jobs.TicksToWork = Ticks;
    Worked.push_back(Entity);
    GrowJobs(&Jobs, People.Total());
    Jobs.TicksToRank -= Ticks;
    if (Jobs.TicksToRank <= 0) {
      RankJobs(&Jobs, Stock.Prices);
      Jobs.TicksToRank = kTicksBetweenRanks;
    }
    FillJobs(&Jobs, People.Heads);
    // a trading class all works, as traders
    for (std::size_t c = 0; c < kSocialClassCount; ++c) {
      if (People.Trade[c] > 0) Jobs.Idle[c] = 0;
    }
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
    const auto Take = [&Stock](const Amounts& Wanted) {
      for (std::size_t r = 0; r < Wanted.size(); ++r) {
        Stock.Used[r] += Wanted[r];
      }
    };
    Amounts Supply(Count, 0);
    Amounts Demand(Count, 0);
    Jobs.Output.assign(Jobs.Jobs.size(), kWholeShare);
    Jobs.ShortOf.assign(Jobs.Jobs.size(), kNoGood);
    for (std::size_t i = 0; i < Jobs.Jobs.size(); ++i) {
      if (Jobs.Filled[i] <= 0) continue;
      const JobSpec& Job = Jobs.Jobs[i];
      // what the turn's ticks use up, as if each worker worked them all
      const int32_t Turns = Jobs.Filled[i] * Ticks;
      const Amounts Inputs = Times(Job.Inputs, Turns, Count);
      const Amounts Upkeep = Times(Job.Upkeep, Turns, Count);
      for (std::size_t r = 0; r < Count; ++r) {
        Demand[r] += (Inputs[r] + Upkeep[r]) / Ticks;
      }
      const auto [Kept, Worn] = Scarcest(Upkeep);
      const int64_t Pace =
          (Jobs.WithoutUpkeep * kWhole + (100 - Jobs.WithoutUpkeep) * Kept) /
          100;
      const Amounts Using = Scaled(Inputs, Pace);
      const auto [Working, Used] = Scarcest(Using);
      // what holds it back most: a missing input stops more than worn
      // upkeep slows
      Jobs.Output[i] = static_cast<int32_t>(Pace * Working / kWhole);
      Jobs.ShortOf[i] = Used != kNoGood ? Used : Worn;
      Take(Scaled(Using, Working));
      const Amounts Made = Scaled(
          Scaled(Times(Job.PerMinute, Turns, Count), Pace), Working);
      for (std::size_t r = 0; r < Count; ++r) {
        Supply[r] += Made[r] / Ticks;
        Stock.Progress[r] += Made[r];
      }
      // worn while working, as far as what is left covers it
      const Amounts Wearing = Scaled(Upkeep, Working);
      Take(Scaled(Wearing, Covers(Wearing)));
    }

    // then the people's needs, from what the jobs leave: each good shared
    // among the classes by what each wants of it, and each class as well
    // off as its scarcest good leaves it
    std::array<Amounts, kSocialClassCount> Wants;
    Amounts Wanted(Count, 0);
    for (std::size_t c = 0; c < kSocialClassCount; ++c) {
      Wants[c] = Times(People.Needs[c], People.Heads[c] * Ticks, Count);
      for (std::size_t r = 0; r < Count; ++r) Wanted[r] += Wants[c][r];
    }
    Amounts Eaten(Count, 0);
    std::vector<int64_t> Shares(Count, kWhole);
    for (std::size_t r = 0; r < Count; ++r) {
      Amounts One(Count, 0);
      One[r] = Wanted[r];
      Shares[r] = Covers(One);
      Eaten[r] = Wanted[r] * Shares[r] / kWhole;
      Demand[r] += Wanted[r] / Ticks;
    }
    Take(Eaten);
    // enough kept back to start each project, though nothing uses it up
    if (const auto* Projects =
            Registry->try_get<CityProjectsComponent>(Entity)) {
      for (const CityProjectSpec& Project : Projects->Available) {
        for (std::size_t r = 0; r < Count && r < Project.Materials.size();
             ++r) {
          Demand[r] += (int64_t{std::max(Project.Materials[r], 0)} * 100 +
                        kStockMinutes - 1) / kStockMinutes;
        }
      }
    }
    for (std::size_t c = 0; c < kSocialClassCount; ++c) {
      int64_t Met = kWhole;
      People.Lacking[c] = kNoGood;
      for (std::size_t r = 0; r < Count; ++r) {
        if (Wants[c][r] > 0 && Shares[r] < Met) {
          Met = Shares[r];
          People.Lacking[c] = static_cast<int32_t>(r);
        }
      }
      People.Met[c] = static_cast<int32_t>(Met);
    }

    // its employed heads' taxes, as well off as their needs leave them
    ClassCounts Employed{};
    for (std::size_t i = 0; i < Jobs.Jobs.size(); ++i) {
      Employed[static_cast<std::size_t>(Jobs.Jobs[i].Class)] += Jobs.Filled[i];
    }
    for (std::size_t c = 0; c < kSocialClassCount; ++c) {
      if (People.Trade[c] > 0) Employed[c] = std::max(People.Heads[c], 0);
    }
    int64_t Taxes = 0;
    for (std::size_t c = 0; c < kSocialClassCount; ++c) {
      Taxes += int64_t{Employed[c]} * std::max(People.Taxes[c], int32_t{0}) *
               People.Met[c] / kWhole;
    }
    Stock.Taxes = Saturated(Taxes);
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

    // an owned city pays its owner its taxes, a coin at a time
    if (Owner == nullptr) continue;
    Stock.Earning += Taxes * Ticks;
    const int64_t Paid = Stock.Earning / kWorkPerUnit;
    Stock.Earning %= kWorkPerUnit;
    if (Paid > 0) AddMoney(Registry, Owner->PlayerID, Paid);
  }
  TradeMarkets(Registry, &Worked);
}

void StaggerWork(CityJobsComponent* City, entt::entity Entity) {
  City->WorkEvery = kTicksPerWork;
  City->TicksToWork =
      static_cast<int32_t>(entt::to_integral(Entity) % kTicksPerWork) + 1;
}

void TradeMarkets(entt::registry* Registry,
                  const std::vector<entt::entity>* Due) {
  // each player's cities in the order the view has them, then each city
  // with no owner, or with goods its player's others haven't, on its own
  std::map<int32_t, std::vector<entt::entity>> Owned;
  std::vector<std::vector<entt::entity>> Markets;
  auto Cities =
      Registry->view<CityStockComponent, CityPopulationComponent>();
  for (const entt::entity City : Cities) {
    const auto* Owner = Registry->try_get<OwnershipComponent>(City);
    if (Owner == nullptr) {
      Markets.push_back({City});
      continue;
    }
    std::vector<entt::entity>& Theirs = Owned[Owner->PlayerID];
    if (Theirs.empty() ||
        Registry->get<CityStockComponent>(Theirs.front()).Goods ==
            Registry->get<CityStockComponent>(City).Goods) {
      Theirs.push_back(City);
    } else {
      Markets.push_back({City});
    }
  }
  for (auto& [Player, Market] : Owned) Markets.push_back(std::move(Market));
  // a market trades on its first city's turn, as often as that city works
  if (Due != nullptr) {
    std::erase_if(Markets, [Due](const std::vector<entt::entity>& Market) {
      return std::find(Due->begin(), Due->end(), Market.front()) ==
             Due->end();
    });
  }

  for (const std::vector<entt::entity>& Market : Markets) {
    const auto* Owner = Registry->try_get<OwnershipComponent>(Market.front());
    // its traders' raise on what it sells, out of kWholeShare
    int64_t Raise = 0;
    for (const entt::entity City : Market) {
      const auto& People = Cities.get<CityPopulationComponent>(City);
      for (std::size_t c = 0; c < kSocialClassCount; ++c) {
        Raise += int64_t{std::max(People.Heads[c], 0)} *
                 std::max(People.Trade[c], 0);
      }
    }
    Raise = std::min<int64_t>(Raise, kMaxTradeBonus);
    const std::vector<ResourceSpec>& Goods =
        Cities.get<CityStockComponent>(Market.front()).Goods;
    int64_t Sales = 0;
    for (std::size_t r = 0; r < Goods.size(); ++r) {
      int64_t Supply = 0;
      int64_t Demand = 0;
      int64_t Held = 0;
      for (const entt::entity City : Market) {
        const auto& Stock = Cities.get<CityStockComponent>(City);
        Supply += Stock.Supply[r];
        Demand += Stock.Demand[r];
        Held += Stock.Stock[r];
      }
      // kept within an int32_t, so shares of it can't overflow, and within
      // what its cities can store between them
      const int32_t Wanted = Saturated(Demand);
      int64_t Left = Saturated(Held);
      int64_t Room = 0;
      int64_t Reserve = 0;
      for (const entt::entity City : Market) {
        Room += Cities.get<CityStockComponent>(City).Storage;
        Reserve += Cities.get<CityStockComponent>(City).Reserve;
      }
      const int32_t Price =
          MarketPrice(Goods[r].BasePrice, Saturated(Supply), Wanted,
                      static_cast<int32_t>(Left));
      const int64_t Kept = std::min(
          std::max(int64_t{Wanted} * kStockMinutes / 100, Reserve), Room);
      const bool Sold = Owner != nullptr && Left > Kept;
      if (Sold) {
        const int64_t Value = (Left - Kept) * Price;
        Sales += Value + Value / kWhole * Raise +
                 Value % kWhole * Raise / kWhole;
        Left = Kept;
      }
      // what is left goes where it is wanted, or where it is kept back
      // when nothing wants it, each city's share of it up to what it can
      // store, and stays put where neither is. what that leaves over fills
      // the first cities with a share and room, then any with room; more
      // than they can all store is lost
      Left = std::min(Left, Room);
      const auto Weight = [Wanted](const CityStockComponent& Stock,
                                   std::size_t Good) {
        return int64_t{Wanted > 0 ? Stock.Demand[Good] : Stock.Reserve};
      };
      const int64_t Weights = Wanted > 0 ? Wanted : Saturated(Reserve);
      int64_t Given = 0;
      for (const entt::entity City : Market) {
        auto& Stock = Cities.get<CityStockComponent>(City);
        Stock.Prices[r] = Price;
        if (Weights == 0) {
          if (Sold) Stock.Stock[r] = 0;
          Stock.Stock[r] = std::min(Stock.Stock[r], Stock.Storage);
          continue;
        }
        Stock.Stock[r] = static_cast<int32_t>(
            std::min({Left * Weight(Stock, r) / Weights, Left - Given,
                      int64_t{Stock.Storage}}));
        Given += Stock.Stock[r];
      }
      for (const bool Sharing : {true, false}) {
        for (const entt::entity City : Market) {
          auto& Stock = Cities.get<CityStockComponent>(City);
          if (Given >= Left || Weights == 0) break;
          if (Sharing && Weight(Stock, r) <= 0) continue;
          const int64_t More =
              std::min(Left - Given, int64_t{Stock.Storage} - Stock.Stock[r]);
          Stock.Stock[r] += static_cast<int32_t>(More);
          Given += More;
        }
      }
    }
    if (Owner != nullptr && Sales > 0) {
      AddMoney(Registry, Owner->PlayerID, Sales);
    }
  }
}

std::vector<CityProblem> FindProblems(const CityJobsComponent& Jobs,
                                      const CityPopulationComponent& People,
                                      const CityStockComponent& Stock) {
  std::vector<CityProblem> Found;
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    if (People.Heads[c] > 0 && People.Met[c] < kWholeShare) {
      Found.push_back({ProblemKind::Short, static_cast<int32_t>(c),
                       People.Lacking[c], People.Met[c] * 100 / kWholeShare});
    }
  }
  for (std::size_t i = 0; i < Jobs.Output.size() && i < Jobs.Filled.size();
       ++i) {
    if (Jobs.Filled[i] > 0 && Jobs.Output[i] < kWholeShare) {
      Found.push_back({ProblemKind::Slowed, static_cast<int32_t>(i),
                       Jobs.ShortOf[i], Jobs.Output[i] * 100 / kWholeShare});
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
        Jobs.Jobs.begin(), Jobs.Jobs.end(), [c](const JobSpec& Job) {
          return static_cast<std::size_t>(Job.Class) == c;
        });
    if (HasJobs && Jobs.Idle[c] > 0) {
      Found.push_back({ProblemKind::Idle, static_cast<int32_t>(c), kNoGood,
                       Jobs.Idle[c]});
    }
  }
  // the worst first: the least met or done, the most out of work
  std::stable_sort(Found.begin(), Found.end(),
                   [](const CityProblem& A, const CityProblem& B) {
                     if (A.Kind != B.Kind) return A.Kind < B.Kind;
                     if (A.Kind == ProblemKind::Idle) {
                       return A.Amount > B.Amount;
                     }
                     return (A.Kind == ProblemKind::Short ||
                             A.Kind == ProblemKind::Slowed) &&
                            A.Amount < B.Amount;
                   });
  if (Found.size() > kMaxProblems) Found.resize(kMaxProblems);
  return Found;
}
