// Copyright (c) 2026 Henry Frodsham
#include "sim/CityHousing.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "sim/CityBuildings.h"
#include "sim/CityPopulation.h"
#include "sim/Globe.h"
#include "sim/SimClock.h"

namespace {
// the zone line's corners, and the turn from one to the next. the turns are
// constants rather than std::cos and std::sin, which differ by platform
// (core/DetMath.h)
constexpr int kOutlineCorners = 48;
constexpr float kOutlineCos = 0.99144486f;  // cos(2 pi / 48)
constexpr float kOutlineSin = 0.13052619f;
// houses spiral out a golden angle apart, which spreads them evenly
constexpr float kGoldenCos = -0.73736888f;
constexpr float kGoldenSin = 0.67549029f;
// the share of the zone houses stand in, clear of its line
constexpr float kHouseReach = 0.85f;
// so a city whose capacity has no limit still has a drawable number
constexpr int32_t kMaxHouses = 2000;

// on Ground's drawn surface under Point, tilted with its slope, or Point
// itself with Up off the globe
GroundPoint Settle(const Vec3& Point, const Vec3& Up, const Globe* Ground) {
  if (Ground == nullptr) {
    return {Point, Up};
  }
  // world space is Globe's own frame moved one Center out (CursorRay.h)
  const Globe::SurfaceSample Surface =
      Ground->SampleSurface(Point - Ground->GetCenter() * 2.f);
  return {Surface.Position + Ground->GetCenter(), Surface.Normal};
}
}  // namespace

float ZoneRadius(const ZoneSpec& Spec, int32_t BaseCapacity,
                 int32_t Capacity) {
  if (BaseCapacity <= 0 || BaseCapacity == kNoCapacity ||
      Capacity == kNoCapacity) {
    return Spec.Radius;
  }
  const float Ratio = static_cast<float>(std::max(Capacity, int32_t{0})) /
                      static_cast<float>(BaseCapacity);
  return Spec.Radius * std::sqrt(Ratio);
}

int32_t HousesFor(const ZoneSpec& Spec, int32_t Capacity) {
  if (Spec.PeoplePerHouse <= 0 || Capacity <= 0) {
    return 0;
  }
  return std::min(Capacity / Spec.PeoplePerHouse, kMaxHouses);
}

CityLayout LayOutCity(const Vec3& Centre, const Vec3& Up, float Radius,
                      int32_t Houses, const Globe* Ground) {
  const Vec3 Across = Up.Perpendicular();
  const Vec3 Along = Up.Cross(Across).Normalised();
  CityLayout Layout;

  float C = 1.f;
  float S = 0.f;
  for (int i = 0; i < kOutlineCorners; ++i) {
    Layout.Outline.push_back(
        Settle(Centre + (Across * C + Along * S) * Radius, Up, Ground));
    const float Turned = C * kOutlineCos - S * kOutlineSin;
    S = C * kOutlineSin + S * kOutlineCos;
    C = Turned;
  }
  // closed: back where it started
  if (!Layout.Outline.empty()) {
    Layout.Outline.push_back(Layout.Outline.front());
  }

  C = 1.f;
  S = 0.f;
  for (int32_t i = 0; i < Houses; ++i) {
    const float Out = Radius * kHouseReach *
                      std::sqrt((static_cast<float>(i) + 0.5f) /
                                static_cast<float>(Houses));
    Layout.Houses.push_back(
        Settle(Centre + (Across * C + Along * S) * Out, Up, Ground));
    const float Turned = C * kGoldenCos - S * kGoldenSin;
    S = C * kGoldenSin + S * kGoldenCos;
    C = Turned;
  }
  return Layout;
}

bool CityProjectsComponent::Start(const std::string& Name) {
  if (Active >= 0) {
    return false;
  }
  const auto Found = std::find_if(
      Available.begin(), Available.end(),
      [&Name](const CityProjectSpec& P) { return P.Name == Name; });
  if (Found == Available.end()) {
    return false;
  }
  Active = static_cast<int32_t>(Found - Available.begin());
  Done = 0;
  Needed = std::max<int64_t>(int64_t{Found->Points} * kWorkPerUnit, 1);
  return true;
}

bool CityProjectsComponent::Enqueue(const std::string& Name, int64_t Ticket) {
  const auto Found = std::find_if(
      Available.begin(), Available.end(),
      [&Name](const CityProjectSpec& P) { return P.Name == Name; });
  if (Found == Available.end()) {
    return false;
  }
  const auto Index = static_cast<int32_t>(Found - Available.begin());
  if (Index == Active ||
      std::find(Queued.begin(), Queued.end(), Index) != Queued.end()) {
    return false;
  }
  QueuedAt.resize(Queued.size(), 0);
  Queued.push_back(Index);
  QueuedAt.push_back(Ticket);
  return true;
}

int32_t CityProjectsComponent::Percent() const {
  if (Active < 0 || Needed <= 0) {
    return 0;
  }
  return static_cast<int32_t>(std::min<int64_t>(Done * 100 / Needed, 100));
}

namespace {
// what City's finished project adds: people it houses, goods it stores and
// levels of its buildings. then none is under way
void Finish(entt::registry* Registry, entt::entity City,
            CityProjectsComponent* Projects, CityBuildingsComponent* Buildings) {
  const CityProjectSpec& Built = Projects->Available[Projects->Active];
  if (auto* People = Registry->try_get<CityPopulationComponent>(City)) {
    if (People->Capacity != kNoCapacity) {
      People->Capacity = static_cast<int32_t>(std::min<int64_t>(
          int64_t{People->Capacity} + Built.Capacity, kNoCapacity - 1));
    }
  }
  if (auto* Stock = Registry->try_get<CityStockComponent>(City);
      Stock != nullptr && Stock->Storage != kNoStorageLimit) {
    Stock->Storage = static_cast<int32_t>(std::min<int64_t>(
        int64_t{Stock->Storage} + std::max(Built.Storage, 0),
        kNoStorageLimit - 1));
  }
  if (Buildings != nullptr) {
    for (const auto& [Name, Levels] : Built.Levels) {
      AddLevels(Buildings, Name, Levels);
    }
  }
  Projects->Active = -1;
  Projects->Done = 0;
  Projects->Needed = 0;
}
}  // namespace

std::vector<entt::entity> AdvanceCityProjects(entt::registry* Registry) {
  std::vector<entt::entity> Finished;
  for (auto [Entity, Projects] :
       Registry->view<CityProjectsComponent>().each()) {
    auto* Buildings = Registry->try_get<CityBuildingsComponent>(Entity);
    if (Buildings != nullptr) {
      if (Projects.Active >= 0) {
        Projects.Done += Buildings->Built;
        Buildings->Built = 0;
      } else {
        BuildQueuedLevel(Buildings);
      }
    }
    if (Projects.Active >= 0 && Projects.Done >= Projects.Needed) {
      Finish(Registry, Entity, &Projects, Buildings);
      Finished.push_back(Entity);
    }
    // then what has waited longest goes next: a queued project, or the first
    // queued level, built from the next tick on. a project's cost was paid
    // when it joined the queue
    if (Projects.Active < 0 && !Projects.Queued.empty() &&
        (Buildings == nullptr || Buildings->Queue.empty() ||
         Projects.QueuedAt.empty() ||
         Projects.QueuedAt.front() < Buildings->Queue.front().Ticket)) {
      const int32_t Next = Projects.Queued.front();
      Projects.Queued.erase(Projects.Queued.begin());
      if (!Projects.QueuedAt.empty()) {
        Projects.QueuedAt.erase(Projects.QueuedAt.begin());
      }
      Projects.Start(Projects.Available[Next].Name);
    }
  }
  std::sort(Finished.begin(), Finished.end());
  return Finished;
}
