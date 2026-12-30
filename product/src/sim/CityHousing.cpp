// Copyright (c) 2026 Henry Frodsham
#include "sim/CityHousing.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "sim/CityBuildings.h"
#include "sim/CityPopulation.h"
#include "sim/Globe.h"
#include "sim/Roads.h"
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
// FitZone looks at kFitRings rings of kFitCorners points each, out to the
// zone's line, and the middle. it slides the zone a kPushStep of its radius
// away from the sea at most kPushSteps times, then shrinks it by kShrink and
// tries again, at most kShrinkSteps times
constexpr int kFitRings = 3;
constexpr int kFitCorners = 24;
constexpr float kFitCos = 0.96592583f;  // cos(2 pi / 24)
constexpr float kFitSin = 0.25881905f;
constexpr int kPushSteps = 32;
constexpr float kPushStep = 0.125f;
constexpr int kShrinkSteps = 8;
constexpr float kShrink = 0.75f;

struct Offset {
  float Across;
  float Along;
};

// the points of a zone FitZone looks at, as shares of its radius
std::vector<Offset> FitOffsets() {
  std::vector<Offset> Offsets = {{0.f, 0.f}};
  for (int Ring = 1; Ring <= kFitRings; ++Ring) {
    const float Share = static_cast<float>(Ring) / kFitRings;
    float C = 1.f;
    float S = 0.f;
    for (int i = 0; i < kFitCorners; ++i) {
      Offsets.push_back({C * Share, S * Share});
      const float Turned = C * kFitCos - S * kFitSin;
      S = C * kFitSin + S * kFitCos;
      C = Turned;
    }
  }
  return Offsets;
}

bool IsSea(const Globe& Ground, uint32_t Id) {
  return Ground.GetTile(Id).GetBiome() == BiomeType::Ocean;
}

// the tile under Point, as the sim looks a tile up (ECSHelper::SpawnCity)
uint32_t TileUnder(const Globe& Ground, const Vec3& Point) {
  return Ground.FindTileAt(Point - Ground.GetCenter());
}

bool TouchesSea(const Globe& Ground, uint32_t Id) {
  if (IsSea(Ground, Id)) return true;
  const Tile& Here = Ground.GetTile(Id);
  for (uint8_t i = 0; i < Here.GetNeighborCount(); ++i) {
    const uint32_t To = Here.GetNeighbor(i);
    if (To < Ground.GetTileCount() && IsSea(Ground, To)) return true;
  }
  return false;
}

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

ZoneFit FitZone(const Vec3& Centre, const Vec3& Up, float Radius,
                const Globe& Ground) {
  const Vec3 Across = Up.Perpendicular();
  const Vec3 Along = Up.Cross(Across).Normalised();
  const std::vector<Offset> Offsets = FitOffsets();
  ZoneFit Fit{Centre, Radius, false};
  // the zone's tiles, and which of them are in the sea
  const auto Look = [&](bool* Wet, float* PushAcross, float* PushAlong) {
    Fit.Coast = false;
    for (const Offset& Point : Offsets) {
      const uint32_t Under = TileUnder(
          Ground, Fit.Middle + Across * (Point.Across * Fit.Radius) +
                      Along * (Point.Along * Fit.Radius));
      Fit.Coast = Fit.Coast || TouchesSea(Ground, Under);
      if (IsSea(Ground, Under)) {
        *Wet = true;
        *PushAcross -= Point.Across;
        *PushAlong -= Point.Along;
      }
    }
  };
  for (int Shrunk = 0; Shrunk <= kShrinkSteps; ++Shrunk) {
    Fit.Middle = Centre;
    for (int Step = 0; Step < kPushSteps; ++Step) {
      bool Wet = false;
      float PushAcross = 0.f;
      float PushAlong = 0.f;
      Look(&Wet, &PushAcross, &PushAlong);
      if (!Wet) return Fit;
      const float Length = std::sqrt(PushAcross * PushAcross +
                                     PushAlong * PushAlong);
      // a zone wet all round has no way to go
      if (Length <= 0.f) break;
      Fit.Middle = Fit.Middle + (Across * PushAcross + Along * PushAlong) *
                                    (kPushStep * Fit.Radius / Length);
    }
    if (Shrunk < kShrinkSteps) Fit.Radius *= kShrink;
  }
  // an islet smaller than the least zone: it stands on the city, as small as
  // it goes
  Fit.Middle = Centre;
  bool Wet = false;
  float Unused = 0.f;
  Look(&Wet, &Unused, &Unused);
  return Fit;
}

std::vector<GroundPoint> GroundLine(const Vec3& From, const Vec3& To,
                                    int Steps, const Globe* Ground) {
  const int Count = std::max(Steps, 1);
  std::vector<GroundPoint> Line;
  Line.reserve(Count + 1);
  for (int i = 0; i <= Count; ++i) {
    const Vec3 Point = From + (To - From) * (static_cast<float>(i) / Count);
    Line.push_back(Settle(Point, Point.Normalised(), Ground));
  }
  return Line;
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
            CityProjectsComponent* Projects,
            CityBuildingsComponent* Buildings) {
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

std::vector<entt::entity> AdvanceCityProjects(entt::registry* Registry,
                                              std::vector<RoadLaid>* Laid) {
  std::vector<entt::entity> Finished;
  // a settlement with no projects, as a village, only builds levels
  for (auto [Entity, Buildings] :
       Registry
           ->view<CityBuildingsComponent>(entt::exclude<CityProjectsComponent>)
           .each()) {
    BuildQueuedLevel(&Buildings);
  }
  for (auto [Entity, Projects] :
       Registry->view<CityProjectsComponent>().each()) {
    auto* Buildings = Registry->try_get<CityBuildingsComponent>(Entity);
    auto* Roads = Registry->try_get<CityRoadsComponent>(Entity);
    const std::int64_t RoadTicket =
        Roads != nullptr && !Roads->Orders.empty()
            ? Roads->Orders.front().Ticket
            : std::numeric_limits<std::int64_t>::max();
    // a road is built when no project is under way, and neither a queued
    // project nor a queued level joined the line before it
    const bool ProjectFirst =
        !Projects.Queued.empty() &&
        (Projects.QueuedAt.empty() || Projects.QueuedAt.front() < RoadTicket);
    const bool RoadFirst =
        RoadTicket != std::numeric_limits<std::int64_t>::max() &&
        Projects.Active < 0 && !ProjectFirst &&
        (Buildings == nullptr || Buildings->Queue.empty() ||
         RoadTicket < Buildings->Queue.front().Ticket);
    if (Buildings != nullptr) {
      if (Projects.Active >= 0) {
        Projects.Done += Buildings->Built;
        Buildings->Built = 0;
      } else if (RoadFirst) {
        auto* Stock = Registry->try_get<CityStockComponent>(Entity);
        if (Stock != nullptr) {
          for (const RoadSegment& Segment : BuildRoad(
                   &RoadsOf(Registry), Roads, Buildings, Stock)) {
            if (Laid != nullptr) Laid->push_back({Entity, Segment});
          }
        }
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
    const bool RoadWaits =
        RoadTicket != std::numeric_limits<std::int64_t>::max() &&
        !Projects.QueuedAt.empty() && Projects.QueuedAt.front() > RoadTicket;
    if (Projects.Active < 0 && !Projects.Queued.empty() && !RoadWaits &&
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

std::vector<ConstructionItem> ConstructionLine(
    const CityBuildingsComponent* Buildings,
    const CityProjectsComponent* Projects, const CityRoadsComponent* Roads) {
  std::vector<ConstructionItem> Line;
  // the ticket each waiting thing joined by, to put them in order
  std::vector<std::pair<int64_t, ConstructionItem>> Waiting;
  if (Projects != nullptr) {
    if (Projects->Active >= 0) {
      Line.push_back({Projects->Available[Projects->Active].Label,
                      {},
                      Projects->Percent(),
                      true});
    }
    for (std::size_t q = 0; q < Projects->Queued.size(); ++q) {
      const int64_t At = q < Projects->QueuedAt.size()
                             ? Projects->QueuedAt[q]
                             : std::numeric_limits<int64_t>::min();
      ConstructionItem Item;
      Item.Label = Projects->Available[Projects->Queued[q]].Label;
      Item.Project = true;
      Waiting.push_back({At, std::move(Item)});
    }
  }
  if (Roads != nullptr) {
    for (const RoadOrder& Order : Roads->Orders) {
      ConstructionItem Item;
      Item.Label = "Road, " + std::to_string(Order.Path.size() - Order.Next) +
                   " tiles";
      Item.Project = true;
      // a road is shown as far as it is laid, once it has been started
      Item.Percent = Order.Path.empty()
                         ? 0
                         : static_cast<int32_t>(Order.Next * 100 /
                                                Order.Path.size());
      Waiting.push_back({Order.Ticket, std::move(Item)});
    }
  }
  if (Buildings != nullptr) {
    for (const QueuedLevel& Level : Buildings->Queue) {
      const BuildingSpec& Spec = Buildings->Buildings[Level.Building];
      ConstructionItem Item;
      Item.Label = Spec.Label;
      Item.Funders = Level.Funders;
      Waiting.push_back({Level.Ticket, std::move(Item)});
    }
  }
  std::stable_sort(Waiting.begin(), Waiting.end(),
                   [](const auto& A, const auto& B) {
                     return A.first < B.first;
                   });
  // with no project under way the first in line is the one being built
  if (!Waiting.empty() && Line.empty() && Buildings != nullptr &&
      !Waiting.front().second.Project) {
    const int64_t Needed =
        int64_t{std::max(Buildings->Buildings[Buildings->Queue.front().Building]
                             .Points,
                         0)} *
        kWorkPerUnit;
    Waiting.front().second.Percent =
        Needed <= 0 ? 100
                    : static_cast<int32_t>(std::min<int64_t>(
                          Buildings->QueueDone * 100 / Needed, 100));
  }
  for (auto& [At, Item] : Waiting) Line.push_back(std::move(Item));
  return Line;
}
