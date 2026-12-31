// Copyright (c) 2026 Henry Frodsham
#include "sim/Caravans.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "engine/core/EventQueue.h"
#include "sim/CityComponents.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/EntityConstructionTemplates.h"
#include "sim/Globe.h"
#include "sim/Pathfinder.h"
#include "sim/SimTick.h"
#include "sim/TransformComponent.h"
#include "sim/TraversalComponents.h"
#include "sim/UnitRenderEvent.h"
#include "sim/Villages.h"

namespace {
int32_t At(const ResourceCounts& Counts, std::size_t r) {
  return r < Counts.size() ? Counts[r] : 0;
}

// the caravans' scene node names, each new one's own
struct CaravanNames {
  uint64_t Next = 0;
};

// the name of City, empty if it has none
std::string CityName(const entt::registry& Registry, entt::entity City) {
  const auto* Name = Registry.valid(City)
                         ? Registry.try_get<CityNameComponent>(City)
                         : nullptr;
  return Name != nullptr ? Name->Name : std::string();
}

// whether City worked this tick (WorkBuildings)
bool Worked(const CityBuildingsComponent& City) {
  return City.TicksToWork == std::max(City.WorkEvery, 1);
}

// the levels of building i every place of which is filled
int32_t StaffedLevels(const CityBuildingsComponent& City, std::size_t i) {
  int32_t Levels = City.Levels[i];
  const ClassCounts& Staff = City.Buildings[i].Staff;
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    if (Staff[c] <= 0) continue;
    const int32_t Hired = i < City.Staffed.size() ? City.Staffed[i][c] : 0;
    Levels = std::min(Levels, Hired / Staff[c]);
  }
  return Levels;
}

// what a level's staff are paid a minute, in hundredths, so a tick's worth
// in kMoneyPerCoin a coin
// a caravan's share of its building's wages a tick: the staff of a level, at
// the Running percent of the caravans' terms
int64_t WageBill(const BuildingSpec& Building, const ClassCounts& Wages,
                 const CaravanTerms& Terms) {
  int64_t Bill = 0;
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    Bill += int64_t{std::max(Building.Staff[c], 0)} * std::max(Wages[c], 0);
  }
  return Bill * Terms.Running / 100;
}

void AddInbound(CityStockComponent* Stock, int32_t Good, int32_t Amount) {
  if (Good < 0) return;
  Stock->Inbound.resize(Stock->Goods.size(), 0);
  if (static_cast<std::size_t>(Good) >= Stock->Inbound.size()) return;
  Stock->Inbound[Good] = std::max(Stock->Inbound[Good] + Amount, 0);
}

void Buy(CityStockComponent* Stock, CaravanComponent* Caravan,
         const Trade& Bought) {
  if (Bought.Amount <= 0) return;
  Stock->Stock[Bought.Good] -= Bought.Amount;
  Caravan->Purse -=
      int64_t{Bought.Amount} * Stock->Prices[Bought.Good] * kMoneyPerCoin;
  Caravan->Good = Bought.Good;
  Caravan->Cargo = Bought.Amount;
}

// sells what of its cargo Stock can store, at Stock's price
void Sell(CityStockComponent* Stock, CaravanComponent* Caravan) {
  if (Caravan->Cargo <= 0 || Caravan->Good < 0 ||
      static_cast<std::size_t>(Caravan->Good) >= Stock->Stock.size()) {
    return;
  }
  int32_t& Held = Stock->Stock[Caravan->Good];
  const int32_t Sold =
      std::clamp(Stock->Storage - Held, int32_t{0}, Caravan->Cargo);
  Held += Sold;
  Caravan->Purse +=
      int64_t{Sold} * Stock->Prices[Caravan->Good] * kMoneyPerCoin;
  Caravan->Cargo -= Sold;
  if (Caravan->Cargo == 0) Caravan->Good = kNoGood;
}
}  // namespace

int32_t Spare(const CityStockComponent& From, std::size_t Good) {
  const int64_t Kept = int64_t{At(From.Demand, Good)} * kStockMinutes / 100;
  return static_cast<int32_t>(
      std::max<int64_t>(At(From.Stock, Good) - Kept, 0));
}

Trade BestTrade(const CityStockComponent& From, const CityStockComponent& To,
                int32_t Capacity, int64_t Purse, int32_t MinLoad) {
  Trade Best;
  const std::size_t Count = std::min(From.Goods.size(), To.Goods.size());
  for (std::size_t r = 0; r < Count; ++r) {
    const int64_t Buy = At(From.Prices, r);
    if (Buy <= 0) continue;
    const int64_t Coming = At(To.Inbound, r);
    int64_t Most = std::min<int64_t>({Capacity, Spare(From, r),
                                      Purse / (Buy * kMoneyPerCoin)});
    if (To.Storage != kNoStorageLimit) {
      Most = std::min<int64_t>(Most, To.Storage - At(To.Stock, r) - Coming);
    }
    for (int64_t Amount = Most;
         Amount > 0 && Amount >= MinLoad && Amount * 4 >= Most; Amount /= 2) {
      const int64_t Held = At(To.Stock, r) + Coming + Amount;
      const int64_t Sell = MarketPrice(
          To.Goods[r].BasePrice, At(To.Supply, r), At(To.Demand, r),
          static_cast<int32_t>(std::min<int64_t>(
              Held, std::numeric_limits<int32_t>::max())),
          To.Reserve);
      const int64_t Gain = Amount * (Sell - Buy);
      if (Gain > Best.Gain) {
        Best = {static_cast<int32_t>(r), static_cast<int32_t>(Amount), Gain};
      }
    }
  }
  return Best;
}

std::optional<float> TripLengths::Find(const Globe& G, BiomeMask Mask,
                                       uint32_t From, uint32_t To) {
  if (For != &G) {
    Clear();
    For = &G;
  }
  if (From == To) return 0.f;
  const auto Found = Known.find({Mask, From, To});
  if (Found != Known.end()) return Found->second;
  const auto [Way, Added] = Searches.try_emplace({Mask, To});
  Search& Each = Way->second;
  if (Added) {
    Each.State = Pathfinder::BeginSearch(G, From, To);
  } else if (std::find(Each.Starts.begin(), Each.Starts.end(), From) ==
             Each.Starts.end()) {
    Pathfinder::Want(Each.State, G, Mask, From);
  } else {
    return std::nullopt;
  }
  Each.Starts.push_back(From);
  return std::nullopt;
}

void TripLengths::Advance(const Globe& G, int Expansions,
                          const RoadMap* Roads) {
  if (Searches.empty() || For != &G) return;
  const auto First = Searches.begin();
  const auto [Mask, To] = First->first;
  Search& Each = First->second;
  if (Pathfinder::Step(Each.State, G, Mask, Expansions, Roads) ==
      PathStatus::InProgress) {
    return;
  }
  // a search runs from its goal, so each start's score is its way's length
  for (const uint32_t From : Each.Starts) {
    Known[{Mask, From, To}] = Pathfinder::Reached(Each.State, From)
                                  ? Each.State.Tiles.at(From).GScore
                                  : kNoWay;
  }
  Searches.erase(First);
}

void TripLengths::Clear() {
  Known.clear();
  Searches.clear();
}

int64_t TripTicks(float Length, float Speed) {
  if (Speed <= 0.f || Length < 0.f) return std::numeric_limits<int32_t>::max();
  const float Seconds = 2.f * Length / Speed;
  return std::max<int64_t>(std::lround(Seconds / kSimTickSeconds), 1);
}

int64_t FoodCost(const CityStockComponent& Market, const CaravanSpec& Caravan,
                 float Distance, int32_t Running) {
  if (Distance <= 0.f) return 0;
  double Cost = 0.0;
  const std::size_t Count = std::min(Caravan.Food.size(), Market.Prices.size());
  for (std::size_t r = 0; r < Count; ++r) {
    Cost += static_cast<double>(Caravan.Food[r]) * Market.Prices[r];
  }
  return std::llround(Cost * Distance * kMoneyPerCoin * Running / 10000.0);
}

Trip BestTrip(const CityStockComponent& Home, const BuildingSpec& Building,
              const ClassCounts& Wages,
              const std::vector<TradePartner>& Partners, int32_t Level) {
  const CaravanSpec& Caravan = Building.Caravan;
  const CaravanTerms Terms = TermsAt(Caravan, Level);
  const int64_t Bill = WageBill(Building, Wages, Terms);
  Trip Best;
  for (const TradePartner& Partner : Partners) {
    if (Partner.Stock == nullptr) continue;
    const int64_t Ticks = TripTicks(Partner.Length, Caravan.Speed);
    // the food is bought at home before it sets out, so the purse buys less
    const int64_t Paying = 100 - std::clamp(Partner.Discount, 0, 100);
    const int64_t Food =
        FoodCost(Home, Caravan, 2.f * Partner.Length, Terms.Running) *
        Paying / 100;
    const int64_t Purse =
        std::max<int64_t>(Terms.Purse * kMoneyPerCoin - Food, 0);
    const Trade Out = BestTrade(Home, *Partner.Stock, Terms.Capacity, Purse,
                                Terms.MinLoad);
    const Trade Back = BestTrade(*Partner.Stock, Home, Terms.Capacity, Purse,
                                 Terms.MinLoad);
    const int64_t Gross = (Out.Gain + Back.Gain) * kMoneyPerCoin - Food;
    const int64_t Earns = Gross - Bill * Ticks * Paying / 100;
    if (Earns > Best.Earns) {
      Best = {Partner.City, Out, Earns, Ticks, Gross, Food};
    }
  }
  return Best;
}

Hop BestHop(const CityStockComponent& Here, const CityStockComponent& Home,
            const BuildingSpec& Building, const ClassCounts& Wages,
            int64_t Purse, float HereToHome,
            const std::vector<HopPartner>& Partners, int32_t Level) {
  const CaravanSpec& Caravan = Building.Caravan;
  const CaravanTerms Terms = TermsAt(Caravan, Level);
  const int64_t Bill = WageBill(Building, Wages, Terms);
  // the ticks to walk Length one way
  const auto Walk = [&Caravan](float Length) {
    return TripTicks(0.5f * Length, Caravan.Speed);
  };
  const int64_t Straight =
      BestTrade(Here, Home, Terms.Capacity, Purse, Terms.MinLoad).Gain *
      kMoneyPerCoin;
  Hop Best;
  for (const HopPartner& Partner : Partners) {
    if (Partner.Stock == nullptr) continue;
    const float Longer = Partner.Length + Partner.ToHome - HereToHome;
    const int64_t Food =
        FoodCost(Home, Caravan, std::max(Longer, 0.f), Terms.Running);
    const int64_t Left = std::max<int64_t>(Purse - Food, 0);
    const Trade Out = BestTrade(Here, *Partner.Stock, Terms.Capacity, Left,
                                Terms.MinLoad);
    const Trade Back = BestTrade(*Partner.Stock, Home, Terms.Capacity, Left,
                                 Terms.MinLoad);
    const int64_t Time = std::max<int64_t>(
        Walk(Partner.Length) + Walk(Partner.ToHome) - Walk(HereToHome), 0);
    const int64_t Extra =
        (Out.Gain + Back.Gain) * kMoneyPerCoin - Straight - Food - Bill * Time;
    if (Extra > Best.Extra) Best = {Partner.City, Out, Extra, Food};
  }
  return Best;
}

CaravanReport ReportCaravan(const entt::registry& Registry,
                            entt::entity Caravan) {
  CaravanReport Report;
  const auto* Of = Registry.try_get<CaravanComponent>(Caravan);
  if (Of == nullptr) return Report;
  Report.Home = CityName(Registry, Of->Home);
  Report.Leg = Of->Leg;
  Report.Market = CityName(Registry, Of->Market);
  Report.Cargo = Of->Cargo;
  Report.Purse = Of->Purse / kMoneyPerCoin;
  Report.Expected = Of->Expected;
  const auto* Buildings = Registry.valid(Of->Home)
                              ? Registry.try_get<CityBuildingsComponent>(
                                    Of->Home)
                              : nullptr;
  if (Buildings != nullptr && Of->Building >= 0 &&
      static_cast<std::size_t>(Of->Building) < Buildings->Buildings.size()) {
    Report.Building = Buildings->Buildings[Of->Building].Label;
  }
  const auto* Stock = Registry.valid(Of->Home)
                          ? Registry.try_get<CityStockComponent>(Of->Home)
                          : nullptr;
  if (Stock != nullptr && Of->Good >= 0 &&
      static_cast<std::size_t>(Of->Good) < Stock->Goods.size()) {
    Report.Good = Stock->Goods[Of->Good].Label;
  }
  return Report;
}

std::string CaravanTitle(const std::string& Home) {
  return Home.empty() ? "City caravan" : Home + " city caravan";
}

ResourceCounts Outgoing(const entt::registry& Registry, entt::entity City) {
  const auto* Stock = Registry.try_get<CityStockComponent>(City);
  ResourceCounts Out(Stock != nullptr ? Stock->Goods.size() : 0, 0);
  for (const auto [Entity, Caravan] :
       Registry.view<const CaravanComponent>().each()) {
    // on its way with what it bought in Source
    const bool Carrying = Caravan.Leg != CaravanLeg::Home;
    if (Carrying && Caravan.Source == City && Caravan.Good >= 0 &&
        static_cast<std::size_t>(Caravan.Good) < Out.size()) {
      Out[Caravan.Good] += Caravan.Cargo;
    }
  }
  return Out;
}

std::vector<MarketSource> Sources(const entt::registry& Registry,
                                  entt::entity City) {
  const auto* Stock = Registry.try_get<CityStockComponent>(City);
  const std::size_t Count = Stock != nullptr ? Stock->Goods.size() : 0;
  std::map<std::string, ResourceCounts> ByCity;
  for (const auto [Entity, Caravan] :
       Registry.view<const CaravanComponent>().each()) {
    // on its way to its market, or home
    const bool Out = Caravan.Leg == CaravanLeg::Out;
    const bool Back = Caravan.Leg == CaravanLeg::Back;
    if (!(Out && Caravan.Market == City) && !(Back && Caravan.Home == City)) {
      continue;
    }
    if (Caravan.Good < 0 || static_cast<std::size_t>(Caravan.Good) >= Count) {
      continue;
    }
    const entt::entity From = Caravan.Source;
    const auto* Named = Registry.valid(From)
                            ? Registry.try_get<CityNameComponent>(From)
                            : nullptr;
    ResourceCounts& Amounts =
        ByCity.try_emplace(Named != nullptr ? Named->Name : "Elsewhere",
                           Count, 0)
            .first->second;
    Amounts[Caravan.Good] += Caravan.Cargo;
  }
  std::vector<MarketSource> Found;
  for (auto& [Name, Amounts] : ByCity) {
    Found.push_back({Name, std::move(Amounts)});
  }
  return Found;
}

void RunCaravans(entt::registry* Registry, EventQueue* RenderQueue,
                 const Globe* G, Pathfinder::RegionCache* Regions,
                 TripLengths* Lengths) {
  if (G == nullptr) return;
  Lengths->Advance(*G, Pathfinder::kExpansionsPerTick, FindRoads(*Registry));
  auto Cities =
      Registry->view<CityBuildingsComponent, CityStockComponent,
                     CityPopulationComponent, TransformComponent,
                     OwnershipComponent>();
  std::map<int32_t, std::vector<entt::entity>> Owned;
  for (const entt::entity City : Cities) {
    Owned[Cities.get<OwnershipComponent>(City).PlayerID].push_back(City);
  }
  const auto TileOf = [G](const Vec3& Position) {
    return G->FindTileAt(Position - G->GetCenter());
  };
  // where a mover of Mask meets City: its own tile, or the anchorage of a
  // city a ship can only reach by sea. InvalidTileID if it can't meet it
  const auto LandingOf = [&](entt::entity City, BiomeMask Mask) {
    return Pathfinder::Landing(
        *G, Mask, TileOf(Cities.get<TransformComponent>(City).Position));
  };
  // the player's other cities with the same goods that a caravan of
  // Building can walk to from Home, and whose way from there is known: the
  // same length either way, near enough
  const auto PartnersOf = [&](entt::entity Home, const BuildingSpec& Building) {
    std::vector<TradePartner> Partners;
    const BiomeMask Mask = BiomeMaskOf(Building.Caravan.Biomes);
    const std::vector<uint32_t>& Reach = Regions->Get(*G, Mask);
    const uint32_t To = LandingOf(Home, Mask);
    if (To == InvalidTileID) return Partners;
    const auto& Goods = Cities.get<CityStockComponent>(Home).Goods;
    for (const entt::entity Other :
         Owned[Cities.get<OwnershipComponent>(Home).PlayerID]) {
      const uint32_t From = LandingOf(Other, Mask);
      const auto& Stock = Cities.get<CityStockComponent>(Other);
      if (Other == Home || From == InvalidTileID || Stock.Goods != Goods ||
          !Pathfinder::MayConnect(Reach, From, To)) {
        continue;
      }
      const std::optional<float> Length = Lengths->Find(*G, Mask, From, To);
      if (Length && *Length != TripLengths::kNoWay) {
        Partners.push_back(
            {Other, &Stock, *Length, TradeDiscount(*Registry, Home, Other)});
      }
    }
    return Partners;
  };
  // the levels of building i its caravans are made by: those staffed, and at
  // least the first, so an unstaffed building's trips can still be weighed
  const auto LevelOf = [](const CityBuildingsComponent& City, std::size_t i) {
    return std::max(StaffedLevels(City, i), int32_t{1});
  };
  const auto TripFrom = [&](entt::entity Home, std::size_t i) {
    const auto& Buildings = Cities.get<CityBuildingsComponent>(Home);
    return BestTrip(Cities.get<CityStockComponent>(Home),
                    Buildings.Buildings[i],
                    Cities.get<CityPopulationComponent>(Home).Wages,
                    PartnersOf(Home, Buildings.Buildings[i]),
                    LevelOf(Buildings, i));
  };

  // the markets a caravan of Building from Home, in Here, could go on to
  // rather than home, whose ways are known; those not yet are asked for
  const auto HopsFrom = [&](entt::entity Home, entt::entity Here,
                            const BuildingSpec& Building,
                            float* HereToHome) {
    std::vector<HopPartner> Hops;
    const BiomeMask Mask = BiomeMaskOf(Building.Caravan.Biomes);
    const std::vector<uint32_t>& Reach = Regions->Get(*G, Mask);
    const uint32_t HomeTile = LandingOf(Home, Mask);
    const uint32_t HereTile = LandingOf(Here, Mask);
    if (HomeTile == InvalidTileID || HereTile == InvalidTileID) return Hops;
    const std::optional<float> Straight =
        Lengths->Find(*G, Mask, HereTile, HomeTile);
    if (!Straight || *Straight == TripLengths::kNoWay) return Hops;
    *HereToHome = *Straight;
    const auto& Goods = Cities.get<CityStockComponent>(Home).Goods;
    for (const entt::entity Other :
         Owned[Cities.get<OwnershipComponent>(Home).PlayerID]) {
      const auto& Stock = Cities.get<CityStockComponent>(Other);
      const uint32_t Tile = LandingOf(Other, Mask);
      if (Tile == InvalidTileID || Other == Home || Other == Here ||
          Stock.Goods != Goods ||
          !Pathfinder::MayConnect(Reach, Tile, HereTile) ||
          !Pathfinder::MayConnect(Reach, Tile, HomeTile)) {
        continue;
      }
      const std::optional<float> Onward =
          Lengths->Find(*G, Mask, Tile, HereTile);
      const std::optional<float> Back =
          Lengths->Find(*G, Mask, Tile, HomeTile);
      if (Onward && Back && *Onward != TripLengths::kNoWay &&
          *Back != TripLengths::kNoWay) {
        Hops.push_back({Other, &Stock, *Onward, *Back});
      }
    }
    return Hops;
  };

  // on a city's turn, each trading building weighs its best trip and, with a
  // level staffed, gains caravans up to its fleet
  if (!Registry->ctx().contains<CaravanNames>()) {
    Registry->ctx().emplace<CaravanNames>();
  }
  auto& Names = Registry->ctx().get<CaravanNames>();
  for (const entt::entity Home : Cities) {
    auto& Buildings = Cities.get<CityBuildingsComponent>(Home);
    if (!Worked(Buildings)) continue;
    const std::size_t Count = Buildings.Buildings.size();
    Buildings.TradeWorth.resize(Count, 0);
    Buildings.Traded.resize(Count, 0);
    Buildings.Caravans.resize(Count, 0);
    for (std::size_t i = 0; i < Count; ++i) {
      const BuildingSpec& Building = Buildings.Buildings[i];
      if (!Building.Trades()) continue;
      const Trip Best = TripFrom(Home, i);
      // the fleet's trips shared among the workers of the levels that make
      // them
      const int32_t Level = LevelOf(Buildings, i);
      Buildings.TradeWorth[i] =
          Best.Market == entt::null
              ? 0
              : int64_t{Building.Caravan.Fleet} * Best.Gross / Best.Ticks /
                    (std::max(Building.StaffPerLevel(), int32_t{1}) * Level);
      const auto& Transform = Cities.get<TransformComponent>(Home);
      while (StaffedLevels(Buildings, i) > 0 &&
             Buildings.Caravans[i] < Building.Caravan.Fleet) {
        CaravanComponent Caravan;
        Caravan.Home = Home;
        Caravan.Building = static_cast<int32_t>(i);
        Caravan.Purse = TermsAt(Building.Caravan, Level).Purse * kMoneyPerCoin;
        Buildings.Traded[i] -= Caravan.Purse;
        ++Buildings.Caravans[i];
        EntityTemplates::BuildCaravan(
            Registry, RenderQueue, Caravan, Building.Caravan,
            "caravan_" + std::to_string(Names.Next++), Transform.Position,
            Transform.Up, Cities.get<OwnershipComponent>(Home).PlayerID,
            CaravanTitle(CityName(*Registry, Home)));
      }
    }
  }

  // each caravan not under way, or whose way has just ended
  std::vector<entt::entity> Gone;
  auto Caravans =
      Registry->view<CaravanComponent, TransformComponent, MovableComponent>();
  for (const entt::entity Entity : Caravans) {
    auto& Caravan = Caravans.get<CaravanComponent>(Entity);
    if (!Cities.contains(Caravan.Home)) {
      if (Caravan.Leg == CaravanLeg::Out && Cities.contains(Caravan.Market)) {
        AddInbound(&Cities.get<CityStockComponent>(Caravan.Market),
                   Caravan.Good, -Caravan.Cargo);
      }
      Gone.push_back(Entity);
      continue;
    }
    // its home may have been renamed
    if (auto* Banner = Registry->try_get<BannerComponent>(Entity)) {
      Banner->Spec.Caption = CaravanTitle(CityName(*Registry, Caravan.Home));
    }
    auto& Buildings = Cities.get<CityBuildingsComponent>(Caravan.Home);
    auto& HomeStock = Cities.get<CityStockComponent>(Caravan.Home);
    const auto SetHidden = [&](bool Hide) {
      if (Caravan.Hidden == Hide) return;
      Caravan.Hidden = Hide;
      RenderQueue->Enqueue(ChangeUnitVisibilityEvent(Entity, !Hide));
    };
    const auto i = static_cast<std::size_t>(Caravan.Building);
    if (i >= Buildings.Buildings.size() || i >= Buildings.Caravans.size()) {
      Gone.push_back(Entity);
      continue;
    }
    if (Caravans.get<MovableComponent>(Entity).IsMoving() ||
        Registry->all_of<PathRequestComponent>(Entity)) {
      SetHidden(false);
      continue;
    }
    const uint32_t Here =
        TileOf(Caravans.get<TransformComponent>(Entity).Position);
    const BiomeMask Walks =
        BiomeMaskOf(Buildings.Buildings[i].Caravan.Biomes);
    const auto HeadFor = [&](entt::entity City) {
      const uint32_t Goal = LandingOf(City, Walks);
      if (Goal != InvalidTileID && Goal != Here) {
        Registry->emplace_or_replace<PathRequestComponent>(Entity, Goal, Here);
      }
    };
    const auto HeadHome = [&] {
      AddInbound(&HomeStock, Caravan.Good, Caravan.Cargo);
      Caravan.Leg = CaravanLeg::Back;
      HeadFor(Caravan.Home);
    };
    const CaravanSpec& Spec = Buildings.Buildings[i].Caravan;
    const int32_t Level = LevelOf(Buildings, i);
    const CaravanTerms Terms = TermsAt(Spec, Level);
    const int64_t Purse = Terms.Purse * kMoneyPerCoin;
    const bool AtHome = Here == LandingOf(Caravan.Home, Walks);
    switch (Caravan.Leg) {
      case CaravanLeg::Home: {
        const bool Surplus = Buildings.Caravans[i] > Spec.Fleet;
        if (Surplus || StaffedLevels(Buildings, i) < 1) {
          // staffing ebbs and flows with the wage, so with no level staffed
          // one waits at home until the post is shut or its levels are gone,
          // and only then pays its purse back
          if (Surplus || Buildings.Levels[i] < 1 ||
              (i < Buildings.Staffing.size() && Buildings.Staffing[i] <= 0)) {
            Buildings.Traded[i] += Caravan.Purse;
            --Buildings.Caravans[i];
            Gone.push_back(Entity);
          }
          break;
        }
        if (!Worked(Buildings)) break;
        const Trip Best = TripFrom(Caravan.Home, i);
        if (Best.Market == entt::null) break;
        // its purse made up, or cut, to what its levels give it
        Buildings.Traded[i] += Caravan.Purse - Purse;
        Caravan.Purse = Purse - Best.Food;
        Caravan.Source = Caravan.Home;
        Caravan.Stops = 0;
        Buy(&HomeStock, &Caravan, Best.Out);
        AddInbound(&Cities.get<CityStockComponent>(Best.Market), Caravan.Good,
                   Caravan.Cargo);
        Caravan.Market = Best.Market;
        Caravan.Expected = Best.Earns / kMoneyPerCoin;
        Caravan.Leg = CaravanLeg::Out;
        HeadFor(Best.Market);
        // the ways between its market and the others, found while it walks,
        // for the hop it may make there
        if (Buildings.Buildings[i].Caravan.Stops > 1) {
          float Unused = 0.f;
          HopsFrom(Caravan.Home, Best.Market, Buildings.Buildings[i], &Unused);
        }
        break;
      }
      case CaravanLeg::Out: {
        if (!Cities.contains(Caravan.Market)) {
          HeadHome();
          break;
        }
        auto& Market = Cities.get<CityStockComponent>(Caravan.Market);
        AddInbound(&Market, Caravan.Good, -Caravan.Cargo);
        const bool Arrived = Here == LandingOf(Caravan.Market, Walks);
        if (Arrived) {
          ++Caravan.Stops;
          Sell(&Market, &Caravan);
          if (Caravan.Cargo == 0) {
            const BuildingSpec& Post = Buildings.Buildings[i];
            Hop Next;
            if (Caravan.Stops < Post.Caravan.Stops) {
              float ToHome = 0.f;
              const std::vector<HopPartner> Hops =
                  HopsFrom(Caravan.Home, Caravan.Market, Post, &ToHome);
              Next = BestHop(Market, HomeStock, Post,
                             Cities.get<CityPopulationComponent>(Caravan.Home)
                                 .Wages,
                             Caravan.Purse, ToHome, Hops, Level);
            }
            Caravan.Source = Caravan.Market;
            if (Next.City != entt::null) {
              // on to another market, eating for the longer way
              Caravan.Purse -= Next.Food;
              Buy(&Market, &Caravan, Next.Out);
              AddInbound(&Cities.get<CityStockComponent>(Next.City),
                         Caravan.Good, Caravan.Cargo);
              Caravan.Market = Next.City;
              HeadFor(Next.City);
              break;
            }
            Buy(&Market, &Caravan,
                BestTrade(Market, HomeStock, Terms.Capacity, Caravan.Purse,
                          Terms.MinLoad));
          }
        }
        HeadHome();
        break;
      }
      case CaravanLeg::Back: {
        AddInbound(&HomeStock, Caravan.Good, -Caravan.Cargo);
        if (!AtHome) {
          // its way home is blocked: it is lost, with its purse and cargo
          --Buildings.Caravans[i];
          Gone.push_back(Entity);
          break;
        }
        // what home can't store is given up
        Sell(&HomeStock, &Caravan);
        Caravan.Cargo = 0;
        Caravan.Good = kNoGood;
        Buildings.Traded[i] += Caravan.Purse - Purse;
        Caravan.Purse = Purse;
        Caravan.Market = entt::null;
        Caravan.Source = entt::null;
        Caravan.Stops = 0;
        Caravan.Leg = CaravanLeg::Home;
        break;
      }
    }
    // idle in a city, it is out of sight until it sets out again
    SetHidden(!Registry->all_of<PathRequestComponent>(Entity));
  }
  for (const entt::entity Entity : Gone) {
    RenderQueue->Enqueue(DestroyUnitRenderObjectsEvent(Entity));
    Registry->destroy(Entity);
  }
}
