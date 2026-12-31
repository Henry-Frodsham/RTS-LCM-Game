// Copyright (c) 2026 Henry Frodsham
#include "sim/StateDump.h"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <filesystem>  // NOLINT(build/c++17)
#include <fstream>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include "engine/core/ErrorReporter.h"
#include "core/GameErrorManifest.h"
#include "sim/BaseComponents.h"
#include "sim/Caravans.h"
#include "sim/CityBuildings.h"
#include "sim/CityComponents.h"
#include "sim/CityHousing.h"
#include "sim/CityPopulation.h"
#include "sim/CityResources.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/StateHash.h"
#include "sim/TransformComponent.h"
#include "sim/TraversalComponents.h"
#include "sim/Roads.h"
#include "sim/SimTick.h"
#include "sim/Treasury.h"
#include "sim/UnitComponents.h"
#include "sim/Villages.h"

// in ProblemKind's and CaravanLeg's orders
constexpr std::array<const char*, 7> kProblemNames = {
    "short",         "slowed",       "store_full", "housing_full",
    "village_short", "village_full", "idle"};
constexpr std::array<const char*, 3> kLegNames = {"home", "out", "back"};

namespace {
using nlohmann::json;

uint32_t Id(entt::entity Entity) { return static_cast<uint32_t>(Entity); }

json Point(const Vec3& V) { return json::array({V.x, V.y, V.z}); }

// a count per class, keyed by the class's blueprint key
template <typename Counts>
json ByClass(const Counts& Values) {
  json Out = json::object();
  for (std::size_t i = 0; i < kSocialClassCount; ++i) {
    Out[kSocialClassNames[i].Key] = Values[i];
  }
  return Out;
}

// a count per good, keyed by the good's blueprint key
json ByGood(const std::vector<ResourceSpec>& Goods,
            const ResourceCounts& Values) {
  json Out = json::object();
  for (std::size_t i = 0; i < Goods.size() && i < Values.size(); ++i) {
    Out[Goods[i].Key] = Values[i];
  }
  return Out;
}

std::string GoodKey(const std::vector<ResourceSpec>& Goods, int32_t Good) {
  return Good >= 0 && static_cast<std::size_t>(Good) < Goods.size()
             ? Goods[Good].Key
             : "";
}

json City(const entt::registry& Registry, entt::entity Entity) {
  json Out = {{"id", Id(Entity)}};
  if (const auto* Name = Registry.try_get<CityNameComponent>(Entity)) {
    Out["name"] = Name->Name;
  }
  if (const auto* Village = Registry.try_get<VillageComponent>(Entity)) {
    Out["village_of"] = Id(Village->Parent);
  }
  const auto* People = Registry.try_get<CityPopulationComponent>(Entity);
  const auto* Stock = Registry.try_get<CityStockComponent>(Entity);
  const auto* Buildings = Registry.try_get<CityBuildingsComponent>(Entity);
  if (People != nullptr) {
    Out["population"] = People->Total();
    Out["capacity"] = People->Capacity;
    Out["heads"] = ByClass(People->Heads);
    Out["met"] = ByClass(People->Met);
    Out["income"] = ByClass(People->Income);
    Out["savings"] = ByClass(People->Savings);
  }
  if (Stock != nullptr) {
    Out["stock"] = ByGood(Stock->Goods, Stock->Stock);
    Out["prices"] = ByGood(Stock->Goods, Stock->Prices);
    Out["supply"] = ByGood(Stock->Goods, Stock->Supply);
    Out["demand"] = ByGood(Stock->Goods, Stock->Demand);
    Out["earned_per_minute"] = Stock->Earned;
  }
  if (Buildings != nullptr) {
    json List = json::array();
    for (std::size_t i = 0; i < Buildings->Buildings.size(); ++i) {
      const int32_t Level =
          i < Buildings->Levels.size() ? Buildings->Levels[i] : 0;
      if (Level == 0) continue;  // only what the city has built
      json Each = {{"name", Buildings->Buildings[i].Name}, {"level", Level}};
      if (i < Buildings->Filled.size()) Each["filled"] = Buildings->Filled[i];
      if (i < Buildings->Profit.size()) Each["profit"] = Buildings->Profit[i];
      List.push_back(std::move(Each));
    }
    Out["buildings"] = std::move(List);
    Out["queued"] = Buildings->Queue.size();
    Out["idle"] = ByClass(Buildings->Idle);
  }
  if (const auto* Projects = Registry.try_get<CityProjectsComponent>(Entity);
      Projects != nullptr && Projects->Active >= 0 &&
      static_cast<std::size_t>(Projects->Active) <
          Projects->Available.size()) {
    Out["project"] = {{"name", Projects->Available[Projects->Active].Name},
                      {"done", Projects->Done},
                      {"needed", Projects->Needed}};
  }
  if (People != nullptr && Stock != nullptr && Buildings != nullptr) {
    json List = json::array();
    for (const CityProblem& Problem :
         FindProblems(*Buildings, *People, *Stock,
                      VillageProblems(Registry, Entity))) {
      List.push_back({{"kind", kProblemNames[static_cast<int>(Problem.Kind)]},
                      {"subject", Problem.Subject},
                      {"good", GoodKey(Stock->Goods, Problem.Good)},
                      {"amount", Problem.Amount}});
    }
    Out["problems"] = std::move(List);
  }
  return Out;
}

json Caravan(const entt::registry& Registry, entt::entity Entity,
            const CaravanComponent& C) {
  const auto* Stock = Registry.valid(C.Home)
                          ? Registry.try_get<CityStockComponent>(C.Home)
                          : nullptr;
  json Out = {{"id", Id(Entity)},
              {"home", Id(C.Home)},
              {"leg", kLegNames[static_cast<int>(C.Leg)]},
              {"cargo", C.Cargo},
              {"purse", C.Purse}};
  if (C.Market != entt::null) Out["market"] = Id(C.Market);
  if (Stock != nullptr) Out["good"] = GoodKey(Stock->Goods, C.Good);
  return Out;
}

json Unit(const entt::registry& Registry, entt::entity Entity) {
  json Out = {{"id", Id(Entity)}};
  if (const auto* Mesh = Registry.try_get<MeshComponent>(Entity)) {
    Out["mesh"] = Mesh->MeshName;
  }
  if (const auto* Health = Registry.try_get<HealthComponent>(Entity)) {
    Out["health"] = Health->Health;
    Out["max_health"] = Health->MaxHealth;
  }
  if (const auto* Move = Registry.try_get<MovableComponent>(Entity)) {
    Out["path_left"] = Move->Path.size();
  }
  Out["in_combat"] = Registry.all_of<InCombatComponent>(Entity);
  return Out;
}
}  // namespace

nlohmann::json DumpSimulation(const entt::registry& Registry, uint64_t Tick) {
  json State = {{"tick", Tick},
                {"seconds", static_cast<double>(Tick) * kSimTickSeconds},
                {"hash", fmt::format("{:016x}", HashSimulation(Registry))}};

  json Money = json::object();
  if (const Treasury* Books = Registry.ctx().find<Treasury>()) {
    for (const auto& [PlayerId, Amount] : Books->Money) {
      Money[std::to_string(PlayerId)] = Amount;
    }
  }
  State["money"] = std::move(Money);
  if (const RoadMap* Roads = Registry.ctx().find<RoadMap>()) {
    State["roads"] = Roads->Tiles().size();
  }

  std::vector<entt::entity> Entities;
  for (const entt::entity Entity : Registry.view<TransformComponent>()) {
    Entities.push_back(Entity);
  }
  std::sort(Entities.begin(), Entities.end());

  json Cities = json::array(), Units = json::array(), Caravans = json::array();
  for (const entt::entity Entity : Entities) {
    const auto* AsCaravan = Registry.try_get<CaravanComponent>(Entity);
    const bool IsCity =
        Registry.any_of<CityPopulationComponent, CityNameComponent>(Entity);
    json Each = IsCity      ? City(Registry, Entity)
                : AsCaravan ? Caravan(Registry, Entity, *AsCaravan)
                            : Unit(Registry, Entity);
    if (const auto* Owner = Registry.try_get<OwnershipComponent>(Entity)) {
      Each["owner"] = Owner->PlayerID;
    }
    Each["position"] = Point(Registry.get<TransformComponent>(Entity).Position);
    (IsCity ? Cities : AsCaravan ? Caravans : Units).push_back(std::move(Each));
  }
  State["counts"] = {{"cities", Cities.size()},
                     {"units", Units.size()},
                     {"caravans", Caravans.size()}};
  State["cities"] = std::move(Cities);
  State["units"] = std::move(Units);
  State["caravans"] = std::move(Caravans);
  return State;
}

StateWatch::StateWatch(std::string WatchPath, int EveryTicks,
                       std::function<Clock::time_point()> NowFn)
    : Path(std::move(WatchPath)),
      UiPath(std::filesystem::path(Path)
                 .replace_extension(".ui.json")
                 .string()),
      Heartbeat(Path + ".watching"),
      Every(std::max(EveryTicks, 1)),
      Now(std::move(NowFn)) {}

bool StateWatch::Watched() const {
  std::error_code Failure;
  const auto Beat = std::filesystem::last_write_time(Heartbeat, Failure);
  return !Failure && Now() - Beat <= kWatcherGone;
}

void StateWatch::OnTick(const entt::registry& Registry) {
  const bool Due = Tick % static_cast<uint64_t>(Every) == 0;
  ++Tick;
  if (!Due || !Watched()) return;
  if (Write(Path, DumpSimulation(Registry, Tick))) {
    Reported = false;  // a later failure is news again
  } else if (!Reported) {
    Reported = true;
    ErrorReporter().Report(ErrorDetail::CreateError(
        GameErrorCode::STATE_WATCH_WRITE_FAILED,
        fmt::format("could not write the game state to {}", Path)));
  }
}

void StateWatch::OnFrame(const std::function<nlohmann::json()>& Dump) {
  const bool Due = UiFailures > 0 || Frame % kUiEveryFrames == 0;
  ++Frame;
  if (!Due || !Watched()) return;
  if (Write(UiPath, Dump())) {
    UiReported = false;
    UiFailures = 0;
  } else if (++UiFailures >= kUiGiveUp && !UiReported) {
    UiReported = true;
    ErrorReporter().Report(ErrorDetail::CreateError(
        GameErrorCode::STATE_WATCH_WRITE_FAILED,
        fmt::format("could not write the UI state to {}", UiPath)));
  }
}

bool StateWatch::Write(const std::string& To, const nlohmann::json& State) {
  const std::string Temporary = To + ".tmp";
  {
    std::ofstream File(Temporary, std::ios::binary | std::ios::trunc);
    if (!File) return false;
    File << State.dump(1);
    if (!File) return false;
  }
  std::error_code Failure;
  std::filesystem::rename(Temporary, To, Failure);
  return !Failure;
}
