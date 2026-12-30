// Copyright (c) 2026 Henry Frodsham
#include "sim/Villages.h"

#include <algorithm>
#include <utility>
#include <vector>

#include "sim/Caravans.h"
#include "sim/CityPopulation.h"
#include "sim/CommonGameObjectComponents.h"

std::vector<entt::entity> VillagesOf(const entt::registry& Registry,
                                     entt::entity City) {
  std::vector<entt::entity> Found;
  for (const auto [Entity, Village] :
       Registry.view<const VillageComponent>().each()) {
    if (Village.Parent == City) Found.push_back(Entity);
  }
  std::sort(Found.begin(), Found.end());
  return Found;
}

int32_t VillageCapacity(const VillageSpec& Spec, int32_t ParentHeads) {
  const int64_t Share = int64_t{std::max(ParentHeads, 0)} *
                        std::clamp(Spec.CapShare, int32_t{0}, int32_t{100}) /
                        100;
  return static_cast<int32_t>(
      std::max<int64_t>(Share, std::max(Spec.Floor, int32_t{0})));
}

int32_t TradeDiscount(const entt::registry& Registry, entt::entity A,
                      entt::entity B) {
  for (const auto [Village, City] : {std::pair{A, B}, std::pair{B, A}}) {
    const auto* Bound = Registry.try_get<VillageComponent>(Village);
    if (Bound != nullptr && Bound->Parent == City) {
      return Bound->Spec.TradeDiscount;
    }
  }
  return 0;
}

std::vector<CityProblem> VillageProblems(const entt::registry& Registry,
                                         entt::entity City) {
  std::vector<CityProblem> Found;
  const std::vector<entt::entity> Villages = VillagesOf(Registry, City);
  for (std::size_t v = 0; v < Villages.size(); ++v) {
    const auto* People =
        Registry.try_get<CityPopulationComponent>(Villages[v]);
    if (People == nullptr) continue;
    const auto Index = static_cast<int32_t>(v);
    for (std::size_t c = 0; c < kSocialClassCount; ++c) {
      if (People->Heads[c] > 0 && People->Met[c] < kWholeShare) {
        Found.push_back({ProblemKind::VillageShort, Index, People->Lacking[c],
                         People->Met[c] * 100 / kWholeShare});
        break;
      }
    }
    if (People->Capacity != kNoCapacity &&
        People->Total() >= People->Capacity) {
      Found.push_back(
          {ProblemKind::VillageFull, Index, kNoGood, People->Capacity});
    }
  }
  return Found;
}

void BindVillages(entt::registry* Registry) {
  for (auto [Entity, Village, People] :
       Registry->view<VillageComponent, CityPopulationComponent>().each()) {
    const auto* Parent =
        Registry->valid(Village.Parent)
            ? Registry->try_get<CityPopulationComponent>(Village.Parent)
            : nullptr;
    People.Capacity =
        VillageCapacity(Village.Spec, Parent != nullptr ? Parent->Total() : 0);
    const auto* Owner =
        Parent != nullptr
            ? Registry->try_get<OwnershipComponent>(Village.Parent)
            : nullptr;
    // copied first: emplacing may grow the pool Owner points into
    if (Owner != nullptr) {
      const int Player = Owner->PlayerID;
      Registry->emplace_or_replace<OwnershipComponent>(Entity, Player);
    }
  }
  for (auto [Entity, Caravan, Owner] :
       Registry->view<CaravanComponent, OwnershipComponent>().each()) {
    const auto* Home = Registry->valid(Caravan.Home)
                           ? Registry->try_get<OwnershipComponent>(Caravan.Home)
                           : nullptr;
    if (Home != nullptr) Owner.PlayerID = Home->PlayerID;
  }
}
