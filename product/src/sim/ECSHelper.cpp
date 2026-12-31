// Copyright (c) 2025 Henry Frodsham
#include "sim/ECSHelper.h"

#include <algorithm>
#include <cmath>
#include <deque>
#include <limits>
#include <map>
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

#include "core/GameErrorManifest.h"
#include "engine/core/CameraSnapshot.h"
#include "sim/EntityConstructionTemplates.h"
#include "sim/GlobeRay.h"
#include "sim/InstanceInboxEvent.h"
#include "sim/SimTick.h"
#include "sim/UnitBanners.h"
#include "sim/UnitPicking.h"
#include "sim/UnitRenderEvent.h"
#include "sim/Villages.h"

// helper class responsible for creating components
// however, doesnt manage or evaluate components
// (thats worldmanagers job)
ECSHelper::ECSHelper(entt::registry* Registry, ErrorReporter* Reporter,
                     SimulationLinks WorldLinks)
    : RegistryToUse(Registry),
      ParentReporter(Reporter),
      Links(std::move(WorldLinks)) {
  CommandQueue = std::make_unique<CommandInbox>();
  LocalQueue = std::make_unique<CommandInbox>();
  LinkBus = std::make_unique<EventBus>();
  LinkInbox = std::make_unique<EventQueue>(LinkBus.get());
  LinkBus->Subscribe<GlobeBuiltEvent>(
      [this](const GlobeBuiltEvent& Event) { OnGlobeBuilt(Event); });
  LinkBus->Subscribe<RegisterPlayerInboxEvent>(
      [this](const RegisterPlayerInboxEvent& Event) {
        OnRegisterPlayerInbox(Event);
      });
  LinkBus->Subscribe<ClearWorldEvent>(
      [this](const ClearWorldEvent&) { ClearWorld(); });
}

namespace {
// one lambda per alternative, for std::visit
template <typename... Handlers>
struct Overloaded : Handlers... {
  using Handlers::operator()...;
};
template <typename... Handlers>
Overloaded(Handlers...) -> Overloaded<Handlers...>;
}  // namespace

void ECSHelper::ApplyQueuedCommands() {
  // the links first: a clear among them is the end of the game the inbox's
  // commands were given for, and takes them with it rather than letting them
  // land in the next one. ApplyCommands dispatches what is left of the links
  LinkInbox->Dispatch();
  ApplyCommands(CommandQueue->Take());
}

void ECSHelper::ApplyCommands(const std::vector<QueuedCommand>& Commands) {
  // first, so a tick's commands see the globe and inboxes sent before it
  LinkInbox->Dispatch();
  for (const QueuedCommand& Queued : Commands) {
    Apply(Queued.Command);
  }
  ApplyLocalCommands();
}

void ECSHelper::ApplyLocalCommands() {
  for (const QueuedCommand& Queued : LocalQueue->Take()) {
    Apply(Queued.Command);
  }
  AdvanceRoadPreviews();
}

void ECSHelper::Apply(const SimCommand& Command) {
  // every alternative needs a case: one without fails to compile. each spawn
  // command is one handler, so an entity is never seen with only some of its
  // components - see EntityConstructionTemplates.h
  std::visit(
      Overloaded{
          [this](const SpawnCityCommand& C) { SpawnCity(C); },
          [this](const SpawnUnitCommand& C) { SpawnUnit(C); },
          [this](const SpawnBlueprintCommand& C) { SpawnFromBlueprint(C); },
          [this](const SelectAtCursorCommand& C) { SelectAtCursor(C); },
          [this](const SelectInBoxCommand& C) { SelectInBox(C); },
          [this](const ClearSelectionCommand& C) { ClearSelection(C); },
          [this](const CancelPathPreviewCommand& C) { CancelPathPreview(C); },
          [this](const MoveUnitCommand& C) { MoveUnit(C); },
          [this](const PreviewPathCommand& C) { PreviewPath(C); },
          [this](const FaceTowardsCommand& C) { FaceTowards(C); },
          [this](const DestroyEntityCommand& C) { TryDestroyEntity(C); },
          [this](const StartCityProjectCommand& C) { StartCityProject(C); },
          [this](const FundBuildingCommand& C) { FundBuilding(C); },
          [this](const BuySharesCommand& C) { BuyShares(C); },
          [this](const BuildRoadCommand& C) { BuildRoad(C); },
          [this](const PreviewRoadCommand& C) { PreviewRoad(C); },
          [this](const FoundVillageCommand& C) { FoundVillage(C); },
          [this](const PreviewSettlementCommand& C) { PreviewSettlement(C); },
      },
      Command);
}

entt::entity ECSHelper::SpawnCity(const SpawnCityCommand& Command) {
  // the land it gathers from, as it stands when founded. none without a globe
  BiomeCounts Land{};
  bool Coast = false;
  SpawnCityCommand Founded = Command;
  if (const Globe* WorldGlobe = CurrentGlobe()) {
    const std::vector<uint32_t> Tiles = TilesAround(
        *WorldGlobe,
        WorldGlobe->FindTileAt(Command.InitialPosition -
                               WorldGlobe->GetCenter()),
        Command.Buildings.Rings);
    for (const uint32_t Id : Tiles) {
      ++Land[static_cast<std::size_t>(WorldGlobe->GetTile(Id).GetBiome())];
    }
    // richer or poorer ground, richer or poorer buildings
    Founded.Buildings = WithRichness(Command.Buildings, *WorldGlobe, Tiles);
    // a city with a zone is on the coast where its zone touches the sea, and
    // one without where the sea is in its land
    if (Command.Zone.Radius > 0.f) {
      const int32_t Capacity = StartingPopulation(Command.Population).Capacity;
      Coast = FitZone(Command.InitialPosition, Command.SurfaceNormal,
                      ZoneRadius(Command.Zone, Capacity, Capacity),
                      *WorldGlobe)
                  .Coast;
    } else {
      Coast = Land[static_cast<std::size_t>(BiomeType::Ocean)] > 0;
    }
  }
  const entt::entity City = EntityTemplates::BuildCity(
      RegistryToUse, Links.RenderQueue, Founded, Land, Coast);
  RefreshCityZone(City);
  return City;
}

void ECSHelper::RefreshCityZone(entt::entity City) {
  auto* Zone = RegistryToUse->try_get<CityZoneComponent>(City);
  if (Zone == nullptr) {
    return;
  }
  const int32_t Capacity =
      RegistryToUse->get<CityPopulationComponent>(City).Capacity;
  const auto& At = RegistryToUse->get<TransformComponent>(City);
  // back from the sea, where there is one
  ZoneFit Fit{At.Position,
              ZoneRadius(Zone->Spec, Zone->BaseCapacity, Capacity), false};
  if (const Globe* Ground = CurrentGlobe()) {
    Fit = FitZone(At.Position, At.Up, Fit.Radius, *Ground);
  }
  Zone->Radius = Fit.Radius;
  Zone->Middle = Fit.Middle;
  // a click anywhere on its ground picks it
  auto& Pick = RegistryToUse->get<SelectableComponent>(City);
  Pick.ZoneMiddle = Zone->Middle;
  Pick.ZoneRadius = Zone->Radius;
  CityLayout Layout =
      LayOutCity(Zone->Middle, At.Up, Zone->Radius,
                 HousesFor(Zone->Spec, Capacity), CurrentGlobe());
  Links.RenderQueue->Enqueue(UpdateCityZoneEvent(
      City, std::move(Layout.Outline), std::move(Layout.Houses),
      Zone->Spec.HouseMesh));
}

void ECSHelper::StartCityProject(const StartCityProjectCommand& Command) {
  const auto Tabs = TabCities();
  const auto Tab = Tabs.find(Command.PlayerId);
  if (Tab == Tabs.end()) {
    return;
  }
  const auto* Owner = RegistryToUse->try_get<OwnershipComponent>(Tab->second);
  auto* Projects = RegistryToUse->try_get<CityProjectsComponent>(Tab->second);
  if (Owner == nullptr || Owner->PlayerID != Command.PlayerId ||
      Projects == nullptr) {
    return;
  }
  // a project the player can't afford isn't started
  const auto Spec = std::find_if(
      Projects->Available.begin(), Projects->Available.end(),
      [&Command](const CityProjectSpec& P) {
        return P.Name == Command.Project;
      });
  auto* Buildings =
      RegistryToUse->try_get<CityBuildingsComponent>(Tab->second);
  if (Spec == Projects->Available.end()) return;
  const int64_t Cost =
      Buildings != nullptr
          ? ConstructionPrice(*Buildings, Spec->Points, Spec->Cost)
          : Spec->Cost;
  if (MoneyOf(*RegistryToUse, Command.PlayerId) < Cost) return;
  // a project waits its turn behind what the city is building, or starts at
  // once with nothing to wait for. one not asked to queue is refused while
  // another project is under way
  const bool Busy = Projects->Active >= 0 || !Projects->Queued.empty() ||
                    (Buildings != nullptr && !Buildings->Queue.empty());
  const bool Waits = Busy && (Command.Queue || Projects->Active < 0);
  const int64_t Ticket = Buildings != nullptr ? Buildings->NextTicket : 0;
  if (Waits ? Projects->Enqueue(Command.Project, Ticket)
            : Projects->Start(Command.Project)) {
    if (Waits && Buildings != nullptr) ++Buildings->NextTicket;
    Spend(RegistryToUse, Command.PlayerId, Cost);
    if (Buildings != nullptr) PayConstructors(Buildings, Cost, Spec->Points);
  }
}

CityBuildingsComponent* ECSHelper::OwnTabBuildings(int PlayerId) {
  const auto Tabs = TabCities();
  const auto Tab = Tabs.find(PlayerId);
  if (Tab == Tabs.end()) return nullptr;
  const auto* Owner = RegistryToUse->try_get<OwnershipComponent>(Tab->second);
  if (Owner == nullptr || Owner->PlayerID != PlayerId) return nullptr;
  return RegistryToUse->try_get<CityBuildingsComponent>(Tab->second);
}

void ECSHelper::BuyShares(const BuySharesCommand& Command) {
  CityBuildingsComponent* City = OwnTabBuildings(Command.PlayerId);
  if (City == nullptr) return;
  for (std::size_t i = 0; i < City->Buildings.size(); ++i) {
    if (City->Buildings[i].Name != Command.Building) continue;
    const int64_t Price = BuyOutPrice(*City, i);
    if (Price > 0 && MoneyOf(*RegistryToUse, Command.PlayerId) >= Price) {
      Spend(RegistryToUse, Command.PlayerId, Price);
      BuyOut(RegistryToUse, City, i);
    }
    return;
  }
}

// where a road from the player's tab city to the tile under To would start and
// end, with no Path yet. an order with no way is reported; a preview, which is
// asked for on every tile the cursor crosses, is not
std::optional<ECSHelper::RoadPlan> ECSHelper::FindRoadEnds(
    int PlayerId, const Vec3& To, bool Report) {
  const Globe* WorldGlobe = CurrentGlobe();
  const auto Tabs = TabCities();
  const auto Tab = Tabs.find(PlayerId);
  if (WorldGlobe == nullptr) return std::nullopt;
  const auto NoCity = [this, Report]() {
    if (Report) {
      ParentReporter->Report(
          ErrorDetail::CreateError(GameErrorCode::ROAD_NO_CITY));
    }
    return std::nullopt;
  };
  if (Tab == Tabs.end()) return NoCity();
  const entt::entity City = Tab->second;
  const auto* Owner = RegistryToUse->try_get<OwnershipComponent>(City);
  const auto* At = RegistryToUse->try_get<TransformComponent>(City);
  auto* Roads = RegistryToUse->try_get<CityRoadsComponent>(City);
  auto* Buildings = RegistryToUse->try_get<CityBuildingsComponent>(City);
  if (Owner == nullptr || Owner->PlayerID != PlayerId || At == nullptr ||
      Roads == nullptr || Buildings == nullptr) {
    return NoCity();
  }
  // near enough another of the player's cities or villages, the road goes to
  // it. near two, it goes to the one it is further within the reach of. one
  // that can lay roads shares the work
  entt::entity Partner = entt::null;
  Vec3 Target = To;
  float Nearest = 1.f;
  for (auto [Other, OtherOwner, OtherAt, OtherBuildings] :
       RegistryToUse
           ->view<OwnershipComponent, TransformComponent,
                  CityBuildingsComponent>()
           .each()) {
    if (Other == City || OtherOwner.PlayerID != PlayerId) continue;
    const auto* OtherRoads =
        RegistryToUse->try_get<CityRoadsComponent>(Other);
    const bool Lays = OtherRoads != nullptr && OtherRoads->Spec.Enabled();
    const bool Village = RegistryToUse->all_of<VillageComponent>(Other);
    if (!Lays && !Village) continue;
    const float Reach =
        WorldGlobe->GetRadius() *
        (Village ? kRoadVillageSnapFraction : kRoadSnapFraction);
    const float Away = (OtherAt.Position - To).Length() / Reach;
    if (Away <= Nearest) {
      Nearest = Away;
      Partner = Lays ? Other : entt::entity{entt::null};
      Target = OtherAt.Position;
    }
  }
  const auto Tiles = ResolveMoveTiles(At->Position, Target);
  if (!Tiles) {
    if (Report) {
      ParentReporter->Report(
          ErrorDetail::CreateError(GameErrorCode::PATH_INVALID_TILE));
    }
    return std::nullopt;
  }
  const auto [Start, Goal] = *Tiles;
  RoadPlan Plan{Roads, Buildings, Start, Goal,
                BiomeMaskOf(Roads->Spec.Biomes)};
  if (Partner != entt::null) {
    Plan.PartnerRoads = RegistryToUse->try_get<CityRoadsComponent>(Partner);
    Plan.PartnerBuildings =
        RegistryToUse->try_get<CityBuildingsComponent>(Partner);
    Plan.PartnerStart = Goal;
  }
  return Plan;
}

// the way the player's tab city would lay a road to the tile under To, or
// none, which is reported
std::optional<ECSHelper::RoadPlan> ECSHelper::PlanCityRoad(int PlayerId,
                                                           const Vec3& To) {
  std::optional<RoadPlan> Plan = FindRoadEnds(PlayerId, To, true);
  if (!Plan) return std::nullopt;
  Plan->Path = PlanRoad(*CurrentGlobe(), &Regions, &RoadsOf(RegistryToUse),
                        Plan->Ground, Plan->Start, Plan->Goal);
  if (Plan->Path.empty()) {
    // a road to where it already starts is no mistake, only nothing to do
    if (Plan->Start != Plan->Goal) {
      ParentReporter->Report(
          ErrorDetail::CreateError(
              GameErrorCode::PATH_DESTINATION_UNREACHABLE));
    }
    return std::nullopt;
  }
  return Plan;
}

namespace {
template <typename Shares>
int64_t TotalPrice(const Shares& Of) {
  int64_t Total = 0;
  for (const auto& Each : Of) Total += Each.Price;
  return Total;
}

template <typename Shares>
bool NothingToBuild(const Shares& Of) {
  return std::all_of(Of.begin(), Of.end(),
                     [](const auto& Each) { return Each.Points == 0; });
}
}  // namespace

// a road to another of the player's cities is shared between them, each
// laying the half nearest it, and each paid for by its own constructors
std::vector<ECSHelper::RoadShare> ECSHelper::QuoteRoad(RoadPlan* Plan) {
  RoadSplit Split = Plan->PartnerRoads != nullptr
                        ? SplitRoad(Plan->Path)
                        : RoadSplit{std::move(Plan->Path), {}};
  std::vector<RoadShare> Shares;
  Shares.push_back({Plan->Roads, Plan->Buildings, Plan->Start,
                    std::move(Split.Near)});
  if (!Split.Far.empty()) {
    Shares.push_back({Plan->PartnerRoads, Plan->PartnerBuildings,
                      Plan->PartnerStart, std::move(Split.Far)});
  }
  if (Shares.size() == 2) {
    Shares[0].Joins = Shares[1].Joins = true;
    Shares[0].Join = Shares[1].Path.back();
    Shares[1].Join = Shares[0].Path.back();
  }
  for (RoadShare& Each : Shares) {
    const int64_t NewCount = static_cast<int64_t>(
        NewTiles(&RoadsOf(RegistryToUse), Each.Path));
    Each.Points = static_cast<int32_t>(std::min<int64_t>(
        NewCount * Each.Roads->Spec.Points,
        std::numeric_limits<int32_t>::max()));
    Each.Price = ConstructionPrice(*Each.Buildings, Each.Points,
                                   NewCount * Each.Roads->Spec.Cost);
  }
  return Shares;
}

void ECSHelper::BuildRoad(const BuildRoadCommand& Command) {
  std::optional<RoadPlan> Plan =
      PlanCityRoad(Command.PlayerId, Command.Position);
  if (!Plan) return;
  // a road to another of the player's cities is shared between them, each
  // laying the half nearest it, and each paid for by its own constructors
  std::vector<RoadShare> Shares = QuoteRoad(&*Plan);
  const int64_t Total = TotalPrice(Shares);
  if (NothingToBuild(Shares)) {
    ParentReporter->Report(
        ErrorDetail::CreateError(GameErrorCode::ROAD_NOTHING_TO_BUILD));
    return;
  }
  if (!Spend(RegistryToUse, Command.PlayerId, Total)) {
    ParentReporter->Report(
        ErrorDetail::CreateError(GameErrorCode::ROAD_UNAFFORDABLE));
    return;
  }
  for (RoadShare& Each : Shares) {
    PayConstructors(Each.Buildings, Each.Price, Each.Points);
    RoadOrder Order;
    Order.Ticket = Each.Buildings->NextTicket++;
    Order.From = Each.From;
    Order.Path = std::move(Each.Path);
    Order.Joins = Each.Joins;
    Order.Join = Each.Join;
    Each.Roads->Orders.push_back(std::move(Order));
  }
}

// only the last place asked for is worth an answer: a cursor crosses several
// tiles in a tick
void ECSHelper::PreviewRoad(const PreviewRoadCommand& Command) {
  RoadPreviews[Command.PlayerId].Next = Command.Position;
}

void ECSHelper::AdvanceRoadPreviews() {
  if (RoadPreviews.empty()) return;
  const int Budget = Pathfinder::ExpansionsPerSearch(RoadPreviews.size());
  for (auto& [PlayerId, Preview] : RoadPreviews) {
    AdvanceRoadPreview(PlayerId, &Preview, Budget);
  }
  std::erase_if(RoadPreviews, [](const auto& Entry) {
    return !Entry.second.Next && !Entry.second.Search;
  });
}

void ECSHelper::AdvanceRoadPreview(int PlayerId, RoadPreview* Preview,
                                   int Budget) {
  // the search under way is finished before the next is begun, so a cursor
  // that never rests still draws a line
  if (!Preview->Search) {
    Preview->Position = *std::exchange(Preview->Next, std::nullopt);
    const std::optional<RoadPlan> Ends =
        FindRoadEnds(PlayerId, Preview->Position, false);
    if (Ends) {
      Preview->Start = Ends->Start;
      Preview->Goal = Ends->Goal;
      Preview->Ground = Ends->Ground;
      Preview->Expansions = kRoadSearchExpansions;
      Preview->Search = BeginRoadSearch(*CurrentGlobe(), &Regions,
                                        Ends->Ground, Ends->Start, Ends->Goal);
    }
    if (!Preview->Search) {
      AnswerRoadPreview(PlayerId, Preview->Position, std::nullopt);
      return;
    }
  }
  const int Share = std::min(Budget, Preview->Expansions);
  const PathStatus Status =
      Pathfinder::Step(*Preview->Search, *CurrentGlobe(), Preview->Ground,
                       Share, &RoadsOf(RegistryToUse));
  Preview->Expansions -= Share;
  if (Status == PathStatus::InProgress && Preview->Expansions > 0) return;

  const AStarState Search = *std::exchange(Preview->Search, std::nullopt);
  std::optional<RoadPlan> Plan =
      FindRoadEnds(PlayerId, Preview->Position, false);
  if (Plan && (Plan->Start != Preview->Start || Plan->Goal != Preview->Goal ||
               Plan->Ground != Preview->Ground)) {
    // another city was picked, or one was founded, while it was searching
    if (!Preview->Next) Preview->Next = Preview->Position;
    return;
  }
  if (Plan && Status == PathStatus::Found) {
    const std::deque<uint32_t> Path = Pathfinder::ReconstructPath(Search);
    Plan->Path.assign(Path.begin(), Path.end());
  } else {
    Plan.reset();
  }
  AnswerRoadPreview(PlayerId, Preview->Position, std::move(Plan));
}

// draws the way a road to Position would go, from the city to the tile, or
// hides the line if there is none, and tells the player what it would cost
void ECSHelper::AnswerRoadPreview(int PlayerId, const Vec3& Position,
                                  std::optional<RoadPlan> Plan) {
  std::vector<Vec3> Points;
  RoadQuoteEvent Quote;
  Quote.Position = Position;
  if (Plan) {
    const Globe& WorldGlobe = *CurrentGlobe();
    Points.reserve(Plan->Path.size() + 1);
    Points.push_back(WorldGlobe.GetTileSurfacePosition(Plan->Start));
    for (const uint32_t Tile : Plan->Path) {
      Points.push_back(WorldGlobe.GetTileSurfacePosition(Tile));
    }
    const std::vector<RoadShare> Shares = QuoteRoad(&*Plan);
    Quote.Valid = true;
    Quote.Nothing = NothingToBuild(Shares);
    Quote.Price = TotalPrice(Shares);
    Quote.Affordable = MoneyOf(*RegistryToUse, PlayerId) >= Quote.Price;
  }
  const auto Inbox = PlayerInboxes.find(PlayerId);
  if (Inbox != PlayerInboxes.end()) {
    Inbox->second->Enqueue(Quote);
  }
  Links.RenderQueue->Enqueue(UpdatePathPreviewEvent(
      std::move(Points), Plan.has_value(), PlayerId, true));
}

void ECSHelper::FundBuilding(const FundBuildingCommand& Command) {
  CityBuildingsComponent* City = OwnTabBuildings(Command.PlayerId);
  if (City == nullptr) return;
  for (std::size_t i = 0; i < City->Buildings.size(); ++i) {
    const BuildingSpec& Building = City->Buildings[i];
    if (Building.Name != Command.Building) continue;
    if (Command.Open) {
      OpenLevel(City, i);
      return;
    }
    const int64_t Price =
        ConstructionPrice(*City, Building.Points, Building.Cost);
    if (MoneyOf(*RegistryToUse, Command.PlayerId) >= Price &&
        FundLevel(City, i, Stake{entt::null, 0, Price})) {
      Spend(RegistryToUse, Command.PlayerId, Price);
      PayConstructors(City, Price, Building.Points);
    }
    return;
  }
}

entt::entity ECSHelper::SpawnUnit(const SpawnUnitCommand& Command) {
  // its range cache starts empty and is filled by the next
  // WorldManager::RefreshUnitRanges, which runs before that tick's combat
  return EntityTemplates::BuildUnit(RegistryToUse, Links.RenderQueue, Command);
}

entt::entity ECSHelper::SpawnFromBlueprint(
    const SpawnBlueprintCommand& Command) {
  const EntityBlueprint* Blueprint = Catalogue.Find(Command.Blueprint);
  if (!Blueprint) {
    ParentReporter->Report(ErrorDetail::CreateError(
        GameErrorCode::UNKNOWN_BLUEPRINT,
        fmt::format("player {} asked for \"{}\", which no blueprint is "
                    "called",
                    Command.PlayerId, Command.Blueprint)));
    return entt::null;
  }
  if (!Blueprint->AllowsBiome(Command.Biome)) {
    return entt::null;
  }

  // the same answer the player's wheel was given, so nothing can be placed
  // that a selection couldn't have offered: a city's units need the city
  // selected
  const std::vector<WheelOption> Options = WheelOptionsFor(Command.PlayerId);
  const bool Offered =
      std::any_of(Options.begin(), Options.end(),
                  [&Command](const WheelOption& Option) {
                    return Option.Kind == WheelActionKind::Spawn &&
                           Option.Blueprint == Command.Blueprint;
                  });
  if (!Offered ||
      MoneyOf(*RegistryToUse, Command.PlayerId) < Blueprint->Cost) {
    return entt::null;
  }
  if (Blueprint->Archetype == EntityArchetype::City) {
    const PlacementProblem Problem =
        SurveyCity(Command.PlayerId, *Blueprint, Command.Position).Problem;
    if (Problem == PlacementProblem::NearCity ||
        Problem == PlacementProblem::Crowded) {
      ParentReporter->Report(
          ErrorDetail::CreateError(GameErrorCode::CITY_CROWDED));
      return entt::null;
    }
  }

  entt::entity Placed = entt::null;
  switch (Blueprint->Archetype) {
    case EntityArchetype::City: {
      Placed = SpawnCity(CityFrom(*Blueprint, Command.NodeName,
                                  Command.EntityName, Command.Position,
                                  Command.SurfaceNormal, Command.PlayerId,
                                  Command.Name));
      if (!Blueprint->Villages.empty()) {
        RegistryToUse->emplace<FoundsVillagesComponent>(Placed,
                                                       Blueprint->Villages);
      }
      break;
    }
    case EntityArchetype::Unit: {
      SpawnUnitCommand Unit(Command.NodeName, Blueprint->Mesh,
                            Command.EntityName, Command.Position,
                            Command.SurfaceNormal, Blueprint->Biomes,
                            Blueprint->Health, Blueprint->Range,
                            Blueprint->Power, Command.PlayerId,
                            Blueprint->Speed);
      Unit.Destroyable = Blueprint->Destroyable;
      Unit.PickRadius = Blueprint->PickRadius;
      Unit.PickHeight = Blueprint->PickHeight;
      Unit.Banner = Blueprint->Banner;
      Placed = SpawnUnit(Unit);
      break;
    }
  }
  if (Placed != entt::null) {
    Spend(RegistryToUse, Command.PlayerId, Blueprint->Cost);
  }
  return Placed;
}

SpawnCityCommand ECSHelper::CityFrom(const EntityBlueprint& Blueprint,
                                     const std::string& NodeName,
                                     const std::string& EntityName,
                                     const Vec3& Position, const Vec3& Up,
                                     int PlayerId,
                                     const std::string& Name) const {
  SpawnCityCommand City(NodeName, Blueprint.Mesh, EntityName, Position, Up,
                        Blueprint.Biomes, Blueprint.UnitsPerMinute, PlayerId);
  City.Trains = Blueprint.Trains;
  City.Destroyable = Blueprint.Destroyable;
  City.PickRadius = Blueprint.PickRadius;
  City.PickHeight = Blueprint.PickHeight;
  City.Banner = Blueprint.Banner;
  City.Name = CleanCityName(Name);
  City.Population = Blueprint.Population;
  City.Resources = Catalogue.Resources();
  City.Buildings = Blueprint.Buildings;
  City.Storage = Blueprint.Storage;
  City.StartingStock = Blueprint.StartingStock;
  City.Zone = Blueprint.Zone;
  City.Projects = Blueprint.Projects;
  City.Road = Blueprint.Road;
  return City;
}

namespace {
// the village blueprint City founds from, if it can found one more
const EntityBlueprint* NextVillage(const entt::registry& Registry,
                                   const EntityCatalogue& Catalogue,
                                   entt::entity City) {
  const auto* Founds = Registry.try_get<FoundsVillagesComponent>(City);
  if (Founds == nullptr) return nullptr;
  const EntityBlueprint* Blueprint = Catalogue.Find(Founds->Blueprint);
  if (Blueprint == nullptr || !Blueprint->Village) return nullptr;
  const std::size_t Has = VillagesOf(Registry, City).size();
  return Has < static_cast<std::size_t>(Blueprint->Village->MaxPerCity)
             ? Blueprint
             : nullptr;
}
}  // namespace

namespace {
bool Allows(const std::vector<BiomeType>& Biomes, BiomeType Biome) {
  return std::find(Biomes.begin(), Biomes.end(), Biome) != Biomes.end();
}

GameErrorCode VillageError(PlacementProblem Problem) {
  switch (Problem) {
    case PlacementProblem::NoSlot:
      return GameErrorCode::VILLAGE_NO_SLOT;
    case PlacementProblem::BadGround:
    case PlacementProblem::TouchesSea:
      return GameErrorCode::VILLAGE_BAD_SITE;
    case PlacementProblem::TooFar:
      return GameErrorCode::VILLAGE_TOO_FAR;
    case PlacementProblem::Crowded:
      return GameErrorCode::VILLAGE_CROWDED;
    case PlacementProblem::NoSettlers:
      return GameErrorCode::VILLAGE_NO_SETTLERS;
    case PlacementProblem::Unaffordable:
      return GameErrorCode::VILLAGE_UNAFFORDABLE;
    default:
      return GameErrorCode::VILLAGE_NO_CITY;
  }
}
}  // namespace

ECSHelper::SettlementSite ECSHelper::SurveyVillage(int PlayerId,
                                                   const Vec3& At) const {
  SettlementSite Site;
  // the first thing wrong is the one reported
  const auto Wrong = [&Site](PlacementProblem Problem) {
    if (Site.Problem == PlacementProblem::None) Site.Problem = Problem;
  };
  const Globe* G = CurrentGlobe();
  const auto Tabs = TabCities();
  const auto Tab = Tabs.find(PlayerId);
  if (G == nullptr || Tab == Tabs.end()) {
    Wrong(PlacementProblem::NoCity);
    return Site;
  }
  const entt::entity Parent = Tab->second;
  const auto* Owner = RegistryToUse->try_get<OwnershipComponent>(Parent);
  const auto* Founds = RegistryToUse->try_get<FoundsVillagesComponent>(Parent);
  const auto* Home = RegistryToUse->try_get<TransformComponent>(Parent);
  const auto* People = RegistryToUse->try_get<CityPopulationComponent>(Parent);
  const EntityBlueprint* Blueprint =
      Founds != nullptr ? Catalogue.Find(Founds->Blueprint) : nullptr;
  if (Owner == nullptr || Owner->PlayerID != PlayerId || Home == nullptr ||
      People == nullptr || Blueprint == nullptr || !Blueprint->Village) {
    Wrong(PlacementProblem::NoCity);
    return Site;
  }
  const VillageSpec& Spec = *Blueprint->Village;
  Site.Parent = Parent;
  Site.Blueprint = Blueprint;
  if (NextVillage(*RegistryToUse, Catalogue, Parent) == nullptr) {
    Wrong(PlacementProblem::NoSlot);
  }

  // the ground suits a specialisation, and none of the village's zone is in
  // the sea: it stands where it was asked to, as large as it should be
  Site.Tile = G->FindTileAt(At - G->GetCenter());
  Site.Biome = G->GetTile(Site.Tile).GetBiome();
  Site.Up = G->GetTileSurfaceNormal(Site.Tile);
  const std::vector<BuildingSpec>& Choices = Blueprint->Buildings.Buildings;
  if (!Blueprint->AllowsBiome(Site.Biome) ||
      std::none_of(Choices.begin(), Choices.end(),
                   [&Site](const BuildingSpec& Each) {
                     return Allows(Each.Biomes, Site.Biome);
                   })) {
    Wrong(PlacementProblem::BadGround);
  }
  Site.Capacity =
      std::max(VillageCapacity(Spec, People->Total()), Spec.Settlers);
  const float Radius =
      ZoneRadius(Blueprint->Zone, Site.Capacity, Site.Capacity);
  Site.Fit = FitZone(At, Site.Up, Radius, *G);
  if (Site.Fit.Radius < Radius || (Site.Fit.Middle - At).Length() > 0.f) {
    Wrong(PlacementProblem::TouchesSea);
    // shown where it was wanted, not where the sea would push it
    Site.Fit.Middle = At;
    Site.Fit.Radius = Radius;
  }

  // measured between the two zones' edges: from the middle of a city whose
  // zone is wider than Radius tiles, no ground is both near and clear
  const auto* Around = RegistryToUse->try_get<CityZoneComponent>(Parent);
  const Vec3 Middle = Around != nullptr ? Around->Middle : Home->Position;
  const float Edge = Around != nullptr ? Around->Radius : 0.f;
  if ((Middle - Site.Fit.Middle).Length() - Edge - Site.Fit.Radius >
      static_cast<float>(Spec.Radius) * G->GetTileSpacing()) {
    Wrong(PlacementProblem::TooFar);
  }
  if (OnSettlement(Site.Fit)) Wrong(PlacementProblem::Crowded);

  // its first heads come from its parent, by its own mix
  PopulationSpec First = Blueprint->Population;
  First.Start = Spec.Settlers;
  First.Capacity = Site.Capacity;
  Site.Settlers = StartingPopulation(First).Heads;
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    if (People->Heads[c] < Site.Settlers[c]) {
      Wrong(PlacementProblem::NoSettlers);
    }
  }
  if (MoneyOf(*RegistryToUse, PlayerId) < Spec.Cost) {
    Wrong(PlacementProblem::Unaffordable);
  }
  return Site;
}

bool ECSHelper::OnSettlement(const ZoneFit& Fit) const {
  for (const auto [Other, Zone] :
       RegistryToUse->view<const CityZoneComponent>().each()) {
    if ((Zone.Middle - Fit.Middle).Length() < Zone.Radius + Fit.Radius) {
      return true;
    }
  }
  return false;
}

ECSHelper::SettlementSite ECSHelper::SurveyCity(
    int PlayerId, const EntityBlueprint& Blueprint, const Vec3& At) const {
  SettlementSite Site;
  const Globe* G = CurrentGlobe();
  if (G == nullptr) {
    Site.Problem = PlacementProblem::BadGround;
    return Site;
  }
  Site.Blueprint = &Blueprint;
  Site.Tile = G->FindTileAt(At - G->GetCenter());
  Site.Biome = G->GetTile(Site.Tile).GetBiome();
  Site.Up = G->GetTileSurfaceNormal(Site.Tile);
  Site.Capacity = StartingPopulation(Blueprint.Population).Capacity;
  const float Radius =
      ZoneRadius(Blueprint.Zone, Site.Capacity, Site.Capacity);
  if (!Blueprint.AllowsBiome(Site.Biome)) {
    // shown where it was wanted: fitted to the land, one asked for at sea
    // would be drawn on the nearest shore
    Site.Fit = {At, Radius, false};
    Site.Problem = PlacementProblem::BadGround;
    return Site;
  }
  Site.Fit = FitZone(At, Site.Up, Radius, *G);
  // between their middles, so a city that grows keeps no one further away
  const float Spacing =
      static_cast<float>(Blueprint.CitySpacing) * G->GetTileSpacing();
  const auto Cities = RegistryToUse->view<const CityZoneComponent>(
      entt::exclude<VillageComponent>);
  for (const auto [Other, Zone] : Cities.each()) {
    if ((Zone.Middle - Site.Fit.Middle).Length() < Spacing) {
      Site.Problem = PlacementProblem::NearCity;
      return Site;
    }
  }
  if (OnSettlement(Site.Fit)) {
    Site.Problem = PlacementProblem::Crowded;
    return Site;
  }
  if (MoneyOf(*RegistryToUse, PlayerId) < Blueprint.Cost) {
    Site.Problem = PlacementProblem::Unaffordable;
  }
  return Site;
}

std::vector<PlacementResource> ECSHelper::ResourcesAt(
    const EntityBlueprint& Blueprint, const SettlementSite& Site) const {
  std::vector<PlacementResource> Found;
  const Globe* G = CurrentGlobe();
  if (G == nullptr || Site.Tile == InvalidTileID) return Found;
  // the land and richness SpawnCity would give it
  const BuildingsSpec& Spec = Blueprint.Buildings;
  const std::vector<uint32_t> Tiles = TilesAround(*G, Site.Tile, Spec.Rings);
  const BiomeCounts Land = LandAround(*G, Site.Tile, Spec.Rings);
  const std::vector<ResourceSpec>& Goods = Catalogue.Resources();
  // by good: whether any building here makes it, the levels of those the
  // ground allows, and their richness, each level's added up
  struct Tally {
    bool Made = false;
    int64_t Levels = 0;
    int64_t Richness = 0;
  };
  std::vector<Tally> Tallies(Goods.size());
  for (const BuildingSpec& Building : Spec.Buildings) {
    if (!Blueprint.Village && !Building.IsLand()) continue;
    const int64_t Levels =
        !Blueprint.Village ? MaxLevels(Building, Land, Site.Fit.Coast)
        : Allows(Building.Biomes, Site.Biome) ? kNoLevelCap
                                              : 0;
    int32_t Richness = kNeutralRichness;
    const int32_t Deposit = FindDeposit(G->GetDeposits(), Building.Deposit);
    if (Levels > 0 && Deposit >= 0) {
      Richness = RichnessAround(*G, Tiles, static_cast<std::size_t>(Deposit),
                                Building.Land);
    }
    for (std::size_t g = 0;
         g < std::min(Goods.size(), Building.PerMinute.size()); ++g) {
      if (Building.PerMinute[g] <= 0) continue;
      Tallies[g].Made = true;
      Tallies[g].Levels += Levels;
      Tallies[g].Richness += Levels * Richness;
    }
  }
  for (std::size_t g = 0; g < Goods.size(); ++g) {
    const Tally& Each = Tallies[g];
    if (!Each.Made) continue;
    PlacementResource Resource{Goods[g].Label};
    if (Each.Levels > 0) {
      Resource.Levels = static_cast<int32_t>(
          std::min<int64_t>(Each.Levels, kNoLevelCap));
      Resource.Richness = static_cast<int32_t>(Each.Richness / Each.Levels);
    }
    Found.push_back(std::move(Resource));
  }
  return Found;
}

void ECSHelper::PreviewSettlement(const PreviewSettlementCommand& Command) {
  UpdateSettlementPreviewEvent Ghost(Command.PlayerId);
  const EntityBlueprint* Blueprint = Catalogue.Find(Command.Blueprint);
  if (Blueprint != nullptr && Blueprint->Archetype == EntityArchetype::City) {
    const SettlementSite Site =
        Blueprint->Village
            ? SurveyVillage(Command.PlayerId, Command.Position)
            : SurveyCity(Command.PlayerId, *Blueprint, Command.Position);
    PlacementSurveyEvent Survey;
    Survey.Position = Command.Position;
    Survey.Problem = Site.Problem;
    Survey.Biome = Site.Biome;
    Survey.Coast = Site.Fit.Coast;
    Survey.Cost =
        Blueprint->Village ? Blueprint->Village->Cost : Blueprint->Cost;
    Survey.Resources = ResourcesAt(*Blueprint, Site);
    const auto Inbox = PlayerInboxes.find(Command.PlayerId);
    if (Inbox != PlayerInboxes.end()) {
      Inbox->second->Enqueue(std::move(Survey));
    }
    if (Site.Tile != InvalidTileID) {
      // close enough together that the ground doesn't poke through between
      constexpr int kRings = 4;
      for (int Ring = 0; Ring <= kRings; ++Ring) {
        Ghost.Rings.push_back(
            LayOutCity(Site.Fit.Middle, Site.Up,
                       Site.Fit.Radius * static_cast<float>(Ring) / kRings, 0,
                       CurrentGlobe())
                .Outline);
      }
      Ghost.Valid = Site.Problem == PlacementProblem::None;
      Ghost.Caption = kBiomeNames[static_cast<std::size_t>(Site.Biome)];
      if (Site.Biome != BiomeType::Ocean) {
        Ghost.Caption += Site.Fit.Coast ? ", coastal" : ", inland";
      }
      Ghost.Houses = LayOutCity(Site.Fit.Middle, Site.Up, Site.Fit.Radius,
                                HousesFor(Blueprint->Zone, Site.Capacity),
                                CurrentGlobe())
                         .Houses;
      Ghost.HouseMesh = Blueprint->Zone.HouseMesh;
    }
  }
  Links.RenderQueue->Enqueue(std::move(Ghost));
}

void ECSHelper::FoundVillage(const FoundVillageCommand& Command) {
  const auto Refuse = [this](GameErrorCode Code) {
    ParentReporter->Report(ErrorDetail::CreateError(Code));
  };
  const SettlementSite Site = SurveyVillage(Command.PlayerId, Command.Position);
  if (Site.Problem != PlacementProblem::None) {
    Refuse(VillageError(Site.Problem));
    return;
  }
  const EntityBlueprint* Blueprint = Site.Blueprint;
  const VillageSpec& Spec = *Blueprint->Village;
  const auto Chosen = std::find_if(
      Blueprint->Buildings.Buildings.begin(),
      Blueprint->Buildings.Buildings.end(),
      [&Command](const BuildingSpec& B) {
        return B.Name == Command.Specialisation;
      });
  if (Chosen == Blueprint->Buildings.Buildings.end() ||
      !Allows(Chosen->Biomes, Site.Biome)) {
    Refuse(GameErrorCode::VILLAGE_BAD_SITE);
    return;
  }
  const entt::entity Parent = Site.Parent;
  const ClassCounts& Settlers = Site.Settlers;
  if (!Spend(RegistryToUse, Command.PlayerId, Spec.Cost)) {
    Refuse(GameErrorCode::VILLAGE_UNAFFORDABLE);
    return;
  }

  const auto* ParentName = RegistryToUse->try_get<CityNameComponent>(Parent);
  SpawnCityCommand Village = CityFrom(
      *Blueprint, Command.NodeName, Command.EntityName, Command.Position,
      Site.Up, Command.PlayerId,
      (ParentName != nullptr ? ParentName->Name + " " : std::string()) +
          Chosen->Label);
  Village.Population.Start = Spec.Settlers;
  Village.Population.Capacity = Site.Capacity;
  // its one building, at a level
  BuildingSpec Building = *Chosen;
  Building.Levels = 1;
  Building.HasLevels = true;
  Village.Buildings.Buildings = {Building};
  const entt::entity Placed = SpawnCity(Village);
  RegistryToUse->emplace<VillageComponent>(Placed, Parent, Spec);
  // each settler brings its share of its class's savings
  auto& Moved = RegistryToUse->get<CityPopulationComponent>(Placed);
  auto* Home = &RegistryToUse->get<CityPopulationComponent>(Parent);
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    const int64_t Share =
        Home->Heads[c] > 0
            ? std::max<int64_t>(Home->Savings[c], 0) / Home->Heads[c] *
                  Settlers[c]
            : 0;
    Home->Heads[c] -= Settlers[c];
    Home->Savings[c] -= Share;
    Moved.Savings[c] = Share;
  }
}

std::vector<WheelOption> ECSHelper::WheelOptionsFor(int PlayerId) const {
  std::vector<WheelOption> Options;
  const auto AddSpawn = [this, &Options](const std::string& Name) {
    const EntityBlueprint* Blueprint = Catalogue.Find(Name);
    if (!Blueprint) {
      return;  // a component naming something the catalogue doesn't have
    }
    const bool Already = std::any_of(
        Options.begin(), Options.end(),
        [&Name](const WheelOption& O) { return O.Blueprint == Name; });
    if (Already) {
      return;
    }
    WheelOption Option;
    Option.Kind = WheelActionKind::Spawn;
    Option.Label = Blueprint->Label;
    Option.Blueprint = Blueprint->Name;
    Option.Archetype = Blueprint->Archetype;
    Option.Cost = Blueprint->Cost;
    Option.Biomes = Blueprint->Biomes;
    Options.push_back(std::move(Option));
  };

  const std::vector<entt::entity> Selected = SelectionOf(PlayerId);
  if (Selected.empty()) {
    for (const std::string& Name : Catalogue.FoundWithoutSelection()) {
      AddSpawn(Name);
    }
    return Options;
  }

  bool AnyDestroyable = false;
  bool CanRoad = false;
  for (const entt::entity Entity : Selected) {
    const auto* Roads = RegistryToUse->try_get<CityRoadsComponent>(Entity);
    const auto* Owner = RegistryToUse->try_get<OwnershipComponent>(Entity);
    CanRoad = CanRoad || (Roads != nullptr && Roads->Spec.Enabled() &&
                          Owner != nullptr && Owner->PlayerID == PlayerId);
    if (const ProducesUnitsComponent* Producer =
            RegistryToUse->try_get<ProducesUnitsComponent>(Entity)) {
      for (const std::string& Name : Producer->Trains) {
        AddSpawn(Name);
      }
    }
    AnyDestroyable =
        AnyDestroyable || RegistryToUse->all_of<DestroyableComponent>(Entity);
  }
  // the tab city, if the player's own, may found a village
  const auto Tabs = TabCities();
  const auto Tab = Tabs.find(PlayerId);
  const auto* TabOwner =
      Tab != Tabs.end()
          ? RegistryToUse->try_get<OwnershipComponent>(Tab->second)
          : nullptr;
  if (TabOwner != nullptr && TabOwner->PlayerID == PlayerId) {
    if (const EntityBlueprint* Village =
            NextVillage(*RegistryToUse, Catalogue, Tab->second)) {
      WheelOption Found;
      Found.Kind = WheelActionKind::Village;
      Found.Label = Village->Label;
      Found.Blueprint = Village->Name;
      Found.Archetype = EntityArchetype::City;
      Found.Biomes = Village->Biomes;
      Found.Cost = Village->Village->Cost;
      for (const BuildingSpec& Building : Village->Buildings.Buildings) {
        Found.Choices.push_back(
            {Building.Name, Building.Label, Building.Biomes});
      }
      Options.push_back(std::move(Found));
    }
  }
  if (CanRoad) {
    WheelOption Road;
    Road.Kind = WheelActionKind::Road;
    Road.Label = "BUILD ROAD";
    Options.push_back(std::move(Road));
  }
  if (AnyDestroyable) {
    WheelOption Destroy;
    Destroy.Kind = WheelActionKind::Destroy;
    Destroy.Label = Catalogue.DestroyLabel();
    Options.push_back(std::move(Destroy));
  }
  return Options;
}

// ------------------------------------------------------------- selection

void ECSHelper::SelectAtCursor(const SelectAtCursorCommand& Command) {
  // the ground first, since it limits how far the ray can reach a unit: one
  // on the far side of the globe is behind it
  GlobeRayHit Ground;
  if (const Globe* WorldGlobe = CurrentGlobe()) {
    Ground = CastWorldRayAtGlobe(*WorldGlobe, Command.Ray);
  }
  const float Reach =
      Ground.DidHit ? Ground.Distance : std::numeric_limits<float>::max();
  SelectablePick Pick;
  if (Command.Screen) {
    Pick.Entity = BannerUnder(*Command.Screen);
  }
  if (!Pick.HasEntity()) {
    Pick = PickSelectable(*RegistryToUse, Command.Ray, Reach);
  }

  SelectionResult Result;
  const OwnershipComponent* Owner =
      Pick.HasEntity()
          ? RegistryToUse->try_get<OwnershipComponent>(Pick.Entity)
          : nullptr;

  if (Owner && Owner->PlayerID == Command.PlayerId) {
    // one of the player's own. shift-clicking one that's already selected
    // takes it back out, which is the only way to drop one unit from a group
    // without rebuilding the group
    const SelectedComponent* Already =
        RegistryToUse->try_get<SelectedComponent>(Pick.Entity);
    if (Command.Additive && Already &&
        Already->PlayerID == Command.PlayerId) {
      Unselect(Pick.Entity);
    } else {
      if (!Command.Additive) {
        UnselectAllOf(Command.PlayerId);
      }
      Select(Pick.Entity, Command.PlayerId);
    }
  } else if (Pick.HasEntity()) {
    // a unit the player can't select: an order to face it. towards the unit
    // itself rather than the ground the ray meets behind it, which at a low
    // camera angle can be well off to one side. it never empties the
    // selection: that is BACK's job
    OrderSelectionToFace(
        Command.PlayerId,
        RegistryToUse->get<TransformComponent>(Pick.Entity).Position);
  } else if (Ground.DidHit) {
    // open ground: an order to face that way, and where the wheel places
    // new cities and units
    OrderSelectionToFace(Command.PlayerId, Ground.HitPoint);
    Result.Ground = Ground;
  }

  Result.Selection = SelectionOf(Command.PlayerId);
  PostSelectionResult(Command.PlayerId, std::move(Result));
}

// the banner drawn at the click, laid out as the player's viewport lays it
// out (UnitBanners.h). there are no banners without a globe to stand on
entt::entity ECSHelper::BannerUnder(
    const SelectAtCursorCommand::ScreenPoint& Screen) const {
  const Globe* WorldGlobe = CurrentGlobe();
  if (!WorldGlobe) {
    return entt::null;
  }
  const std::vector<UnitBanner> Banners = BannersIn(*RegistryToUse);
  const std::vector<PlacedBanner> Placed =
      LayOutBanners(Banners, Screen.Camera, WorldGlobe->GetCenter(),
                    WorldGlobe->GetRadius());
  return BannerAt(Banners, Placed, Screen.X, Screen.Y);
}

void ECSHelper::SelectInBox(const SelectInBoxCommand& Command) {
  if (!Command.Additive) {
    UnselectAllOf(Command.PlayerId);
  }

  // in entity order, so units selected together are ordered the same way
  // every run
  const ScreenBoxVolume Volume = Command.Camera.BoxVolume(
      Command.X0, Command.Y0, Command.X1, Command.Y1);
  for (const entt::entity Entity :
       SelectablesInBox(*RegistryToUse, Volume, Command.Camera.Position,
                        CurrentGlobe())) {
    const OwnershipComponent* Owner =
        RegistryToUse->try_get<OwnershipComponent>(Entity);
    if (!Owner || Owner->PlayerID != Command.PlayerId) {
      continue;  // somebody else's army is not a box drag away
    }
    const SelectedComponent* Already =
        RegistryToUse->try_get<SelectedComponent>(Entity);
    if (Already && Already->PlayerID == Command.PlayerId) {
      continue;  // a box only ever adds, and keeps the lead where it was
    }
    Select(Entity, Command.PlayerId);
  }

  SelectionResult Result;
  Result.Selection = SelectionOf(Command.PlayerId);
  PostSelectionResult(Command.PlayerId, std::move(Result));
}

void ECSHelper::ClearSelection(const ClearSelectionCommand& Command) {
  UnselectAllOf(Command.PlayerId);
  PostSelectionResult(Command.PlayerId, SelectionResult());
}

void ECSHelper::CancelPathPreview(const CancelPathPreviewCommand& Command) {
  // a road still being searched for would put the line back
  RoadPreviews.erase(Command.PlayerId);
  // collected first, for the same reason as UnselectAllOf
  std::vector<entt::entity> Searching;
  auto Requests =
      RegistryToUse->view<PathPreviewRequestComponent, OwnershipComponent>();
  for (auto [Entity, Request, Ownership] : Requests.each()) {
    if (Ownership.PlayerID == Command.PlayerId) {
      Searching.push_back(Entity);
    }
  }
  for (const entt::entity Entity : Searching) {
    RegistryToUse->remove<PathPreviewRequestComponent>(Entity);
  }

  auto Movers = RegistryToUse->view<MovableComponent, OwnershipComponent>();
  for (auto [Entity, Mover, Ownership] : Movers.each()) {
    if (Ownership.PlayerID == Command.PlayerId) {
      Mover.PreviewPath.clear();
    }
  }

  // sent from this thread, so it lands behind any line a search finished
  // earlier this tick
  Links.RenderQueue->Enqueue(UpdatePathPreviewEvent({}, false,
                                                    Command.PlayerId));
}

void ECSHelper::OnGlobeBuilt(const GlobeBuiltEvent& Event) {
  Links.World = Event.World;
  Regions.Clear();
  RoadPreviews.clear();
}

void ECSHelper::OnRegisterPlayerInbox(const RegisterPlayerInboxEvent& Event) {
  if (Event.Inbox == nullptr) {
    PlayerInboxes.erase(Event.PlayerId);
    return;
  }
  PlayerInboxes[Event.PlayerId] = Event.Inbox;

  // whatever was held for them, in the order it happened
  const auto Held = HeldResults.find(Event.PlayerId);
  if (Held != HeldResults.end()) {
    for (SelectionResult& Result : Held->second) {
      Event.Inbox->Enqueue(SelectionResultEvent(std::move(Result)));
    }
    HeldResults.erase(Held);
    return;
  }

  // with nothing held, their selection as it stands, so their wheel has its
  // buttons before they have clicked anything: a new player has to be able
  // to found their first city
  SelectionResult Current;
  Current.Selection = SelectionOf(Event.PlayerId);
  PostSelectionResult(Event.PlayerId, std::move(Current));
}

void ECSHelper::PostSelectionResult(int PlayerId, SelectionResult Result) {
  Result.Options = WheelOptionsFor(PlayerId);
  for (const entt::entity Entity : Result.Selection) {
    if (const CityNameComponent* City =
            RegistryToUse->try_get<CityNameComponent>(Entity)) {
      Result.City = City->Name;
      break;
    }
  }
  const auto Inbox = PlayerInboxes.find(PlayerId);
  if (Inbox != PlayerInboxes.end()) {
    Inbox->second->Enqueue(SelectionResultEvent(std::move(Result)));
    return;
  }
  std::vector<SelectionResult>& Held = HeldResults[PlayerId];
  if (Held.size() >= kMaxHeldResults) {
    Held.erase(Held.begin());
  }
  Held.push_back(std::move(Result));
}

void ECSHelper::PostUnitProgress(int PlayerId, float Progress) {
  PendingUnitProgress[PlayerId] += Progress;
}

void ECSHelper::SendUnitProgress() {
  for (auto Pending = PendingUnitProgress.begin();
       Pending != PendingUnitProgress.end();) {
    const auto Inbox = PlayerInboxes.find(Pending->first);
    if (Inbox == PlayerInboxes.end()) {
      ++Pending;  // kept, summed, until they have an inbox
      continue;
    }
    Inbox->second->Enqueue(UnitProgressEvent(Pending->second));
    Pending = PendingUnitProgress.erase(Pending);
  }
}

std::unordered_map<int, entt::entity> ECSHelper::TabCities() const {
  // each player's first selected city: the one their tab is for
  // (PostSelectionResult)
  std::unordered_map<int, std::pair<uint64_t, entt::entity>> Firsts;
  for (auto [Entity, Selected, Name] :
       RegistryToUse->view<SelectedComponent, CityNameComponent>().each()) {
    const auto [First, New] = Firsts.try_emplace(
        Selected.PlayerID, std::make_pair(Selected.Order, Entity));
    if (!New && Selected.Order < First->second.first) {
      First->second = {Selected.Order, Entity};
    }
  }
  std::unordered_map<int, entt::entity> Tabs;
  for (const auto& [PlayerId, First] : Firsts) {
    Tabs.emplace(PlayerId, First.second);
  }
  return Tabs;
}

template <typename Event>
void ECSHelper::SendIfChanged(int PlayerId, const Event& Now,
                              std::unordered_map<int, Event>* Sent) {
  const auto Inbox = PlayerInboxes.find(PlayerId);
  if (Inbox == PlayerInboxes.end()) {
    return;
  }
  const auto Last = Sent->find(PlayerId);
  if (Last != Sent->end() && Last->second == Now) {
    return;
  }
  Sent->insert_or_assign(PlayerId, Now);
  Inbox->second->Enqueue(Now);
}

namespace {
// where each class of City's people works, by kind of building, or for a
// class that invests, what it owns of each kind of building across every city,
// and where each class's income comes from, by kind of building
void FillSpread(const entt::registry& Registry, entt::entity City,
                const CityPopulationComponent& People,
                CityPopulationEvent* Event) {
  Event->Invests = People.Invests;
  std::array<std::map<std::string, int64_t>, kSocialClassCount> Owned;
  for (const auto [Entity, Buildings] :
       Registry.view<const CityBuildingsComponent>().each()) {
    for (std::size_t i = 0; i < Buildings.Owners.size(); ++i) {
      for (const Stake& Owner : Buildings.Owners[i]) {
        if (Owner.IsState() || Owner.City != City || Owner.Paid <= 0) continue;
        const auto Class = static_cast<std::size_t>(Owner.Class);
        if (Class < kSocialClassCount) {
          Owned[Class][Buildings.Buildings[i].Label] += Owner.Paid;
        }
      }
    }
  }
  const auto* Here = Registry.try_get<CityBuildingsComponent>(City);
  for (std::size_t c = 0; c < kSocialClassCount; ++c) {
    std::vector<SpreadShare>& Spread = Event->Spread[c];
    if (Here != nullptr && Here->WagesTaken[c] > 0) {
      Event->Earnings[c].push_back({"Wages", Here->WagesTaken[c]});
    }
    for (std::size_t i = 0; Here != nullptr && i < Here->Dividend.size(); ++i) {
      if (Here->Dividend[i][c] > 0) {
        Event->Earnings[c].push_back(
            {Here->Buildings[i].Label + " dividends", Here->Dividend[i][c]});
      }
    }
    if (People.Invests[c] > 0) {
      for (const auto& [Label, Paid] : Owned[c]) {
        Spread.push_back({Label, Paid});
      }
    } else if (Here != nullptr) {
      for (std::size_t i = 0; i < Here->Staffed.size(); ++i) {
        if (Here->Staffed[i][c] > 0) {
          Spread.push_back({Here->Buildings[i].Label, Here->Staffed[i][c]});
        }
      }
      if (Here->Idle[c] > 0) Spread.push_back({"Unemployed", Here->Idle[c]});
    }
  }
}
}  // namespace

void ECSHelper::SendCityPopulations() {
  for (const auto& [PlayerId, City] : TabCities()) {
    if (const auto* People =
            RegistryToUse->try_get<CityPopulationComponent>(City)) {
      CityPopulationEvent Event(People->Heads, People->Capacity, People->Met);
      Event.Living = People->Living;
      Event.Income = People->Income;
      for (std::size_t c = 0; c < kSocialClassCount; ++c) {
        Event.Savings[c] = static_cast<int32_t>(std::clamp<int64_t>(
            People->Savings[c] / kMoneyPerCoin /
                std::max<int64_t>(People->Heads[c], 1),
            std::numeric_limits<int32_t>::min(),
            std::numeric_limits<int32_t>::max()));
      }
      FillSpread(*RegistryToUse, City, *People, &Event);
      SendIfChanged(PlayerId, Event, &SentPopulations);
    }
  }
}

void ECSHelper::SendCityResources() {
  for (const auto& [PlayerId, City] : TabCities()) {
    if (const auto* Stock = RegistryToUse->try_get<CityStockComponent>(City)) {
      SendIfChanged(PlayerId,
                    CityResourcesEvent({Stock->Goods, Stock->Stock,
                                        Stock->Supply, Stock->Demand,
                                        Stock->Prices, Stock->Inbound,
                                        Outgoing(*RegistryToUse, City),
                                        Sources(*RegistryToUse, City)}),
                    &SentStocks);
    }
  }
}

void ECSHelper::SendCaravans() {
  // each player's earliest selected caravan of their own
  std::unordered_map<int, std::pair<uint64_t, entt::entity>> Firsts;
  for (auto [Entity, Selected, Caravan, Owner] :
       RegistryToUse
           ->view<SelectedComponent, CaravanComponent, OwnershipComponent>()
           .each()) {
    if (Owner.PlayerID != Selected.PlayerID) continue;
    const auto [First, New] = Firsts.try_emplace(
        Selected.PlayerID, std::make_pair(Selected.Order, Entity));
    if (!New && Selected.Order < First->second.first) {
      First->second = {Selected.Order, Entity};
    }
  }
  for (const auto& [PlayerId, Inbox] : PlayerInboxes) {
    const auto First = Firsts.find(PlayerId);
    SendIfChanged(PlayerId,
                  First == Firsts.end()
                      ? CaravanEvent(std::nullopt)
                      : CaravanEvent(ReportCaravan(*RegistryToUse,
                                                   First->second.second)),
                  &SentCaravans);
  }
}

void ECSHelper::SendMoney() {
  std::unordered_map<int32_t, int64_t> Trends;
  std::unordered_map<int32_t, int64_t> Pools;
  const auto Cities =
      RegistryToUse->view<const CityStockComponent, const OwnershipComponent>();
  for (const auto [City, Stock, Owner] : Cities.each()) {
    Trends[Owner.PlayerID] += Stock.Earned;
    if (const auto* Buildings =
            RegistryToUse->try_get<CityBuildingsComponent>(City)) {
      for (const int64_t Put : Buildings->Pool) Pools[Owner.PlayerID] += Put;
    }
  }
  for (const auto& [PlayerId, Inbox] : PlayerInboxes) {
    SendIfChanged(PlayerId,
                  MoneyEvent(MoneyOf(*RegistryToUse, PlayerId),
                             Trends[PlayerId],
                             Pools[PlayerId] / kMoneyPerCoin),
                  &SentMoney);
  }
}

namespace {
// a stake's holder as the player reads it: the state, or a class of a city
std::string HolderName(const entt::registry& Registry, const Stake& Owner) {
  if (Owner.IsState()) return "State";
  const auto Class = static_cast<std::size_t>(std::clamp<int32_t>(
      Owner.Class, 0, static_cast<int32_t>(kSocialClassCount) - 1));
  std::string Holder = kSocialClassNames[Class].Label;
  const auto* Named = Registry.valid(Owner.City)
                          ? Registry.try_get<CityNameComponent>(Owner.City)
                          : nullptr;
  if (Named != nullptr) Holder += " of " + Named->Name;
  return Holder;
}

// who pays for Funders: the state if it does, and private investors if any
// other holder does, each named once
std::string PayersOf(const std::vector<Stake>& Funders) {
  const auto Any = [&Funders](bool State) {
    return std::any_of(Funders.begin(), Funders.end(), [State](const Stake& S) {
      return S.IsState() == State;
    });
  };
  if (Any(true) && Any(false)) return "State, Private investors";
  return Any(true) ? "State" : Any(false) ? "Private investors" : "";
}
}  // namespace

void ECSHelper::SendCityBuildings() {
  for (const auto& [PlayerId, City] : TabCities()) {
    const auto* Buildings =
        RegistryToUse->try_get<CityBuildingsComponent>(City);
    if (Buildings == nullptr) continue;
    static const int64_t kTicksPerMinute =
        static_cast<int64_t>(std::lround(60.f / kSimTickSeconds));
    std::vector<BuildingReport> Reports;
    for (std::size_t i = 0; i < Buildings->Buildings.size(); ++i) {
      const BuildingSpec& Spec = Buildings->Buildings[i];
      BuildingReport Report{Spec.Label, Buildings->Levels[i],
                            Buildings->Places(i), Buildings->Filled[i],
                            Spec.Name};
      Report.Profit = static_cast<int32_t>(Buildings->Profit[i] *
                                           kTicksPerMinute / kMoneyPerCoin);
      Report.Revenue = static_cast<int32_t>(Buildings->Revenue[i] *
                                            kTicksPerMinute / kMoneyPerCoin);
      if (i < Buildings->Spent.size()) {
        const auto PerMinute = [](int64_t Money) {
          return static_cast<int32_t>(Money * kTicksPerMinute / kMoneyPerCoin);
        };
        Report.Inputs = PerMinute(Buildings->Spent[i].Inputs);
        Report.Upkeep = PerMinute(Buildings->Spent[i].Upkeep);
        Report.Wages = PerMinute(Buildings->Spent[i].Wages);
        const auto* Market = RegistryToUse->try_get<CityStockComponent>(City);
        const auto& Goods = Buildings->Spent[i].Goods;
        for (std::size_t r = 0; Market != nullptr && r < Goods.size() &&
                                r < Market->Goods.size();
             ++r) {
          if (Goods[r] > 0) {
            Report.InputGoods.push_back(
                {Market->Goods[r].Label, PerMinute(Goods[r])});
          }
        }
      }
      int64_t State = 0;
      int64_t Total = 0;
      for (const Stake& Owner : Buildings->Owners[i]) {
        Total += Owner.Paid;
        if (Owner.IsState()) State += Owner.Paid;
        if (Owner.Paid <= 0) continue;
        const std::string Holder = HolderName(*RegistryToUse, Owner);
        const auto Same = std::find_if(
            Report.Owners.begin(), Report.Owners.end(),
            [&Holder](const OwnerShare& Each) {
              return Each.Holder == Holder;
            });
        if (Same != Report.Owners.end()) {
          Same->Paid += Owner.Paid;
        } else {
          Report.Owners.push_back({Holder, Owner.Paid});
        }
      }
      Report.StateShare =
          Total > 0 ? static_cast<int32_t>(State * 100 / Total) : 100;
      if (Buildings->Levels[i] < Buildings->MaxLevels[i]) {
        Report.Cost = ConstructionPrice(*Buildings, Spec.Points, Spec.Cost);
      }
      Report.BuyPrice = BuyOutPrice(*Buildings, i);
      Report.Investing = std::any_of(
          Buildings->Queue.begin(), Buildings->Queue.end(),
          [i](const QueuedLevel& Level) {
            return Level.Building == static_cast<int32_t>(i) &&
                   std::any_of(Level.Funders.begin(), Level.Funders.end(),
                               [](const Stake& S) { return !S.IsState(); });
          });
      Reports.push_back(std::move(Report));
    }
    CityBuildingsEvent Event(std::move(Reports), Buildings->Idle,
                             Buildings->Security);
    for (const ConstructionItem& Item : ConstructionLine(
             Buildings, RegistryToUse->try_get<CityProjectsComponent>(City),
             RegistryToUse->try_get<CityRoadsComponent>(City))) {
      Event.Construction.push_back(
          {Item.Label,
           Item.Open      ? "Private investors"
           : Item.Project ? "State"
                          : PayersOf(Item.Funders),
           Item.Percent, Item.Project, Item.Open});
    }
    const auto* People = RegistryToUse->try_get<CityPopulationComponent>(City);
    if (People != nullptr) Event.Wages = People->Wages;
    const auto* Stock = RegistryToUse->try_get<CityStockComponent>(City);
    if (People != nullptr && Stock != nullptr) {
      // named as the player sees them
      const auto GoodLabel = [Stock](int32_t Good) {
        return Good >= 0 && static_cast<std::size_t>(Good) < Stock->Goods.size()
                   ? Stock->Goods[Good].Label
                   : std::string();
      };
      const std::vector<entt::entity> Villages =
          VillagesOf(*RegistryToUse, City);
      for (const CityProblem& Problem :
           FindProblems(*Buildings, *People, *Stock,
                        VillageProblems(*RegistryToUse, City))) {
        std::string Subject;
        if (Problem.Kind == ProblemKind::VillageShort ||
            Problem.Kind == ProblemKind::VillageFull) {
          const auto* Name = RegistryToUse->try_get<CityNameComponent>(
              Villages[Problem.Subject]);
          if (Name != nullptr) Subject = Name->Name;
        } else if (Problem.Kind == ProblemKind::Slowed) {
          Subject = Buildings->Buildings[Problem.Subject].Label;
        } else if (Problem.Subject >= 0) {
          Subject = kSocialClassNames[Problem.Subject].Label;
        }
        Event.Problems.push_back({Problem.Kind, Subject,
                                  GoodLabel(Problem.Good), Problem.Amount,
                                  Problem.NoneComing});
      }
    }
    if (const auto* Village = RegistryToUse->try_get<VillageComponent>(City);
        Village != nullptr && RegistryToUse->valid(Village->Parent)) {
      if (const auto* Name =
              RegistryToUse->try_get<CityNameComponent>(Village->Parent)) {
        Event.Parent = Name->Name;
      }
    }
    if (const auto* Founds =
            RegistryToUse->try_get<FoundsVillagesComponent>(City)) {
      const EntityBlueprint* Blueprint = Catalogue.Find(Founds->Blueprint);
      if (Blueprint != nullptr && Blueprint->Village) {
        Event.Villages =
            static_cast<int32_t>(VillagesOf(*RegistryToUse, City).size());
        Event.MaxVillages = Blueprint->Village->MaxPerCity;
      }
    }
    SendIfChanged(PlayerId, Event, &SentBuildings);
  }
}

void ECSHelper::SendCityProjects() {
  for (const auto& [PlayerId, City] : TabCities()) {
    if (const auto* Projects =
            RegistryToUse->try_get<CityProjectsComponent>(City)) {
      // as its builders price them
      std::vector<CityProjectSpec> Priced = Projects->Available;
      if (const auto* Buildings =
              RegistryToUse->try_get<CityBuildingsComponent>(City)) {
        for (CityProjectSpec& Each : Priced) {
          Each.Cost = ConstructionPrice(*Buildings, Each.Points, Each.Cost);
        }
      }
      CityProjectsEvent Event(std::move(Priced), Projects->Active,
                              Projects->Percent());
      Event.Queued = Projects->Queued;
      if (const auto* Stock =
              RegistryToUse->try_get<CityStockComponent>(City)) {
        Event.Goods = Stock->Goods;
      }
      SendIfChanged(PlayerId, Event, &SentProjects);
    }
  }
}

void ECSHelper::Select(entt::entity Entity, int PlayerId) {
  Links.RenderQueue->Enqueue(ChangeEntMaterialEvent(Entity, "RED_UNIT"));

  // the indicators are deliberately not touched here. being selected is one
  // of two reasons a unit shows a health bar and an arrow, and the other
  // (having recently been damaged) is not visible from this function - so
  // the answer is left to the one pass that can see both
  // (WorldManager::RefreshUnitIndicators), and all this does is record who
  // did the selecting
  RegistryToUse->emplace_or_replace<SelectedComponent>(Entity, PlayerId,
                                                      NextSelectionOrder++);
}

void ECSHelper::Unselect(entt::entity Entity) {
  Links.RenderQueue->Enqueue(ChangeEntMaterialEvent(Entity, "WHITE"));

  // a unit deselected mid fight keeps its indicators until the damage window
  // runs out - see Select
  RegistryToUse->remove<SelectedComponent>(Entity);
}

void ECSHelper::UnselectAllOf(int PlayerId) {
  // collected first: removing a component from the view being walked would
  // move the one after it into its place
  for (const entt::entity Entity : SelectionOf(PlayerId)) {
    Unselect(Entity);
  }
}

std::vector<entt::entity> ECSHelper::SelectionOf(int PlayerId) const {
  std::vector<std::pair<uint64_t, entt::entity>> Ordered;
  auto Selected = RegistryToUse->view<const SelectedComponent>();
  for (auto [Entity, Selection] : Selected.each()) {
    if (Selection.PlayerID == PlayerId) {
      Ordered.emplace_back(Selection.Order, Entity);
    }
  }
  std::sort(Ordered.begin(), Ordered.end());

  std::vector<entt::entity> Entities;
  Entities.reserve(Ordered.size());
  for (const auto& [Order, Entity] : Ordered) {
    Entities.push_back(Entity);
  }
  return Entities;
}

// a click on the map is an order to face that way. nothing about a unit's
// position or its path changes - only which way it is pointing, which is what
// decides whether IsTargetWithinFrontArc will let its attacks land. anything
// selected with nothing to turn (a city) is left alone
void ECSHelper::OrderSelectionToFace(int PlayerId, const Vec3& Point) {
  std::vector<entt::entity> Units = SelectionOf(PlayerId);
  if (!Units.empty()) {
    CommandQueue->Enqueue(
        FaceTowardsCommand(PlayerId, std::move(Units), Point));
  }
}

void ECSHelper::FaceTowards(const FaceTowardsCommand& Command) {
  for (const entt::entity Entity : Command.Units) {
    // only the player's own, still alive: a unit can die or change hands
    // between the click and the order being carried out
    if (!RegistryToUse->valid(Entity)) {
      continue;
    }
    const OwnershipComponent* Owner =
        RegistryToUse->try_get<OwnershipComponent>(Entity);
    if (!Owner || Owner->PlayerID != Command.PlayerId) {
      continue;
    }
    const Vec3& Point = Command.Point;
    TransformComponent* Transform =
        RegistryToUse->try_get<TransformComponent>(Entity);
    FacingComponent* Facing = RegistryToUse->try_get<FacingComponent>(Entity);
    if (!Transform || !Facing) {
      continue;
    }

    if (!ComputeSurfaceFacing(Transform->Position, Point, Transform->Up,
                              &Facing->Forward)) {
      continue;
    }

    if (RegistryToUse->all_of<FacingArrowComponent>(Entity)) {
      Links.RenderQueue->Enqueue(UpdateFacingArrowOrientationEvent(
          Entity, Facing->Forward, Transform->Up));
    }
  }
}

void ECSHelper::MoveUnit(const MoveUnitCommand& Event) {
  if (!RegistryToUse->valid(Event.Entity)) {
    return;
  }
  OwnershipComponent* OComp =
      RegistryToUse->try_get<OwnershipComponent>(Event.Entity);
  TransformComponent* Transform =
      RegistryToUse->try_get<TransformComponent>(Event.Entity);
  MovableComponent* MovComp =
      RegistryToUse->try_get<MovableComponent>(Event.Entity);
  if (!OComp || !Transform || !MovComp) {
    return;
  }
  // a caravan goes where its trade takes it (Caravans.h)
  if (!MovComp->CanMoveOn(Event.SelectedBiome) ||
      RegistryToUse->all_of<CaravanComponent>(Event.Entity)) {
    return;
  }
  if (OComp->PlayerID == Event.PlayerId) {
    // success - resolve the tile-graph endpoints and hand off to the
    // incremental pathfinder rather than teleporting directly. The actual
    // walk happens in WorldManager::AdvanceMovingEntities once a path is
    // found (WorldManager::AdvancePathRequests)
    const auto Tiles = ResolveMoveTiles(Transform->Position, Event.Position);
    if (!Tiles) {
      ParentReporter->Report(
          ErrorDetail::CreateError(GameErrorCode::PATH_INVALID_TILE));
      return;
    }
    const auto [StartTile, GoalTile] = *Tiles;

    // a new move order stops the unit where it is and re-routes, rather
    // than letting it glide on the old path while the new search resolves.
    // also drops any in-flight preview so it can't linger once the unit is
    // actually walking a different path
    MovComp->Path.clear();
    MovComp->PreviewPath.clear();
    RegistryToUse->remove<PathPreviewRequestComponent>(Event.Entity);
    Links.RenderQueue->Enqueue(
        UpdatePathPreviewEvent({}, false, OComp->PlayerID));

    RegistryToUse->emplace_or_replace<PathRequestComponent>(
        Event.Entity, GoalTile, StartTile);
  }
}

void ECSHelper::PreviewPath(const PreviewPathCommand& Event) {
  if (!RegistryToUse->valid(Event.Entity)) {
    return;
  }
  OwnershipComponent* OComp =
      RegistryToUse->try_get<OwnershipComponent>(Event.Entity);
  TransformComponent* Transform =
      RegistryToUse->try_get<TransformComponent>(Event.Entity);
  MovableComponent* MovComp =
      RegistryToUse->try_get<MovableComponent>(Event.Entity);
  if (!OComp || !Transform || !MovComp) {
    return;
  }
  if (!MovComp->CanMoveOn(Event.SelectedBiome) ||
      RegistryToUse->all_of<CaravanComponent>(Event.Entity)) {
    return;
  }
  if (OComp->PlayerID != Event.PlayerId) {
    return;
  }

  // unlike a real move order, a preview missing its tiles is a constant,
  // expected occurrence while dragging over water/mountains - not an error
  const auto Tiles = ResolveMoveTiles(Transform->Position, Event.Position);
  if (!Tiles) {
    return;
  }
  const auto [StartTile, GoalTile] = *Tiles;

  RegistryToUse->emplace_or_replace<PathPreviewRequestComponent>(
      Event.Entity, GoalTile, StartTile);
}

std::optional<std::pair<uint32_t, uint32_t>> ECSHelper::ResolveMoveTiles(
    const Vec3& StartWorldPos, const Vec3& DestinationWorldPos) {
  // no globe yet means no tiles to walk between. the callers then go no
  // further, so neither reaches the pathfinder without a globe
  const Globe* WorldGlobe = CurrentGlobe();
  if (!WorldGlobe) {
    return std::nullopt;
  }
  const uint32_t GoalTile =
      WorldGlobe->FindTileAt(DestinationWorldPos - WorldGlobe->GetCenter());
  const uint32_t StartTile =
      WorldGlobe->FindTileAt(StartWorldPos - WorldGlobe->GetCenter());

  if (GoalTile == InvalidTileID || StartTile == InvalidTileID) {
    return std::nullopt;
  }
  return std::make_pair(StartTile, GoalTile);
}

void ECSHelper::TryDestroyEntity(const DestroyEntityCommand& Event) {
  if (!RegistryToUse->valid(Event.Entity)) {
    return;
  }
  const OwnershipComponent* Owner =
      RegistryToUse->try_get<OwnershipComponent>(Event.Entity);
  if (!Owner || Owner->PlayerID != Event.PlayerId) {
    return;  // only an entity's owner can order it destroyed
  }
  if (!RegistryToUse->all_of<DestroyableComponent>(Event.Entity)) {
    return;  // and only one the wheel could have offered to destroy
  }
  DestroyEntity(Event.Entity);
}

void ECSHelper::DestroyEntity(entt::entity Entity) {
  // the render objects and the entity go together. destroying only the
  // render side used to leave the entity behind with
  // OgreComponent/MeshComponent pointing at freed Ogre objects, which combat
  // then read the next tick.
  //
  // objects the render side hasn't made yet are made and then destroyed in
  // turn - see DestroyUnitRenderObjectsEvent
  Links.RenderQueue->Enqueue(DestroyUnitRenderObjectsEvent(Entity));

  const SelectedComponent* Selected =
      RegistryToUse->try_get<SelectedComponent>(Entity);
  const std::optional<int> SelectedBy =
      Selected ? std::optional<int>(Selected->PlayerID) : std::nullopt;

  // anything else still holding this handle (range caches,
  // AttackedByComponent's Attacker) checks registry.valid() before using it
  RegistryToUse->destroy(Entity);

  // the player's copy of their selection still has it. this is how they hear
  // it has gone: it used to check every handle against the registry from
  // its own thread, while this thread was destroying them
  if (SelectedBy) {
    SelectionResult Result;
    Result.Selection = SelectionOf(*SelectedBy);
    PostSelectionResult(*SelectedBy, std::move(Result));
  }
}

void ECSHelper::DestroyAllEntities() {
  // copied first: destroying while iterating the registry's own list
  // invalidates it
  auto All = RegistryToUse->view<entt::entity>();
  const std::vector<entt::entity> Doomed(All.begin(), All.end());
  for (entt::entity Entity : Doomed) {
    DestroyEntity(Entity);
  }
}

void ECSHelper::ClearWorld() {
  DestroyAllEntities();
  // entity ids start again from the first, as they do in a new registry: the
  // simulation's own state depends on them (StaggerWork, HashSimulation), so
  // a game played after this is the game a new simulation would play
  RegistryToUse->storage<entt::entity>().clear();
  ClearMoney(RegistryToUse);
  RoadsOf(RegistryToUse).Clear();
  Links.RenderQueue->Enqueue(RoadsLaidEvent({}, 0, true));
  CommandQueue->Clear();
  LocalQueue->Clear();
  RoadPreviews.clear();
  // every player is forgotten until the next game registers their inbox
  // again, and so is what each was last sent: a later game tells a player
  // everything afresh rather than leaving them with what they were last told
  PlayerInboxes.clear();
  HeldResults.clear();
  PendingUnitProgress.clear();
  SentPopulations.clear();
  SentStocks.clear();
  SentProjects.clear();
  SentBuildings.clear();
  SentCaravans.clear();
  SentMoney.clear();
  NextSelectionOrder = 0;
}
