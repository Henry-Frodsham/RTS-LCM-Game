// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <entt/entt.hpp>
#include <map>            // NOLINT(build/include_order)
#include <memory>         // NOLINT
#include <optional>       // NOLINT(build/include_order)
#include <string>         // NOLINT(build/include_order)
#include <unordered_map>  // NOLINT(build/include_order)
#include <utility>        // NOLINT(build/include_order)
#include <vector>         // NOLINT(build/include_order)

#include "sim/BaseComponents.h"
#include "sim/CityComponents.h"
#include "sim/CityPopulation.h"
#include "sim/CityResources.h"
#include "sim/CommonGameObjectComponents.h"
#include "sim/ECSFactoryEvent.h"
#include "sim/EntityBlueprints.h"
#include "sim/InstanceInboxEvent.h"
#include "engine/core/ErrorReporter.h"
#include "sim/SimCommand.h"
#include "sim/SimulationLinks.h"
#include "engine/core/SimMath.h"
#include "sim/TransformComponent.h"
#include "sim/TraversalComponents.h"
#include "sim/Treasury.h"
#include "sim/UnitComponents.h"
#include "sim/WorldEvent.h"

// creates ECS entities
// seperated from WorldManager to consider future implementation of multiple ECS
// registries this class doesnt wrap entt::registry itself or change its
// behaviour, it simply contains construction templates for common components
class ECSHelper {
 public:
  ECSHelper(entt::registry* Registry, ErrorReporter* Reporter,
            SimulationLinks WorldLinks);

  // entt::registry::try_get is only defined for a handle the registry still
  // knows about. world thread only, like everything else that reads the
  // registry: a player's selection hears of deaths from the simulation
  // instead (see DestroyEntity)
  bool IsValidEntity(entt::entity Entity) const {
    return RegistryToUse != nullptr && RegistryToUse->valid(Entity);
  }

  template <typename T>
  T* TryGetComponent(entt::entity entity) {
    return RegistryToUse->try_get<T>(entity);
  }

  // build a whole city or unit at once and return it (see
  // EntityConstructionTemplates.h). the spawn commands on CommandQueue come
  // here; code already on the world thread, tests included, can call them
  // directly
  entt::entity SpawnCity(const SpawnCityCommand& Command);
  entt::entity SpawnUnit(const SpawnUnitCommand& Command);

  // what SpawnBlueprintCommand's blueprints are looked up in. WorldManager
  // hands it the one from resources/entities before the world thread
  // starts; until then there are none, so no wheel offers to place anything.
  // world thread only once the simulation is running
  // every player starts with its starting money (Treasury.h)
  void SetCatalogue(EntityCatalogue Blueprints) {
    Catalogue = std::move(Blueprints);
    SetStartingMoney(RegistryToUse, Catalogue.StartingMoney());
  }
  const EntityCatalogue& GetCatalogue() const { return Catalogue; }

  // the buttons PlayerId's interaction wheel gets for their selection as it
  // stands, worked out from the components of what is in it (WheelOption.h):
  // first everything a selected entity trains, in selection order and in the
  // order each lists them, then destroy if any of them is destroyable. with
  // nothing selected, what the catalogue lets a player found on their own.
  // none appears twice. world thread only
  std::vector<WheelOption> WheelOptionsFor(int PlayerId) const;

  // places the blueprint if it is one of PlayerId's wheel options and allows
  // the biome it is placed on, and returns it; entt::null otherwise. world
  // thread only
  entt::entity SpawnFromBlueprint(const SpawnBlueprintCommand& Command);

  // the one way an entity leaves the simulation, whether it was killed in
  // combat or destroyed on its owner's order: its render objects go, then the
  // entity. if it was in a player's selection, that player is posted their
  // selection without it, so nothing outside the world thread has to ask the
  // registry which of its handles are still alive. world thread only
  void DestroyEntity(entt::entity Entity);

  // DestroyEntity for every entity there is. world thread only
  void DestroyAllEntities();

  // the game has been left for the menu (ClearWorldEvent): every entity
  // goes, and nothing of the match is left for a later one to inherit - no
  // money, no queued commands, no player's inbox or last sent results - and
  // entity ids start again from the first. world thread only
  void ClearWorld();

  // unit production for PlayerId: the world thread adds to it as cities
  // produce, and SendUnitProgress sends each player their total at the end
  // of the tick (UnitProgressEvent, InstanceInboxEvent.h). world thread only
  void PostUnitProgress(int PlayerId, float Progress);
  void SendUnitProgress();

  // sends each player the population of the city on their management tab,
  // the one they selected first (CityPopulationEvent), when it has changed
  // since the last they were sent. world thread only
  void SendCityPopulations();
  // and its market (CityResourcesEvent), likewise
  void SendCityResources();
  // and what it can build, and how far it is (CityProjectsEvent), likewise
  void SendCityProjects();
  // and its jobs and security (CityBuildingsEvent), likewise
  void SendCityBuildings();
  // each player with an inbox the first of their own caravans they have
  // selected (CaravanEvent), or none, when it has changed
  void SendCaravans();
  // each player with an inbox their money (MoneyEvent), when it has changed
  void SendMoney();

  // sizes City's zone to its capacity, picks it by the whole zone, and sends
  // the render side its line and houses (UpdateCityZoneEvent). nothing for
  // a city with no zone. world thread only
  void RefreshCityZone(entt::entity City);

  // the globe the simulation works on: SimulationLinks::World until a
  // GlobeBuiltEvent arrives on LinkInbox. null before there is one. world
  // thread only
  const Globe* CurrentGlobe() const { return Links.World; }

  // connected regions of CurrentGlobe() per movement mask, dropped whenever
  // a new globe arrives. world thread only
  Pathfinder::RegionCache& PathRegions() { return Regions; }

  // PlayerId's selection as the simulation holds it, the longest selected
  // first. world thread only, like everything else that reads the registry
  std::vector<entt::entity> SelectionOf(int PlayerId) const;

  // the simulation's one inbox (SimCommand.h). any thread may queue a
  // command here; the world thread applies them at the start of every tick
  // (WorldManager::Tick calls ApplyQueuedCommands). code already on the
  // world thread calls the handlers' public counterparts directly instead
  std::unique_ptr<CommandInbox> CommandQueue;

  // the commands that only change what this machine shows its own players:
  // selecting, clearing a selection, and path previews. never sent to the
  // other machines of a match, so they needn't wait for lockstep: the main
  // loop applies them between ticks (WorldManager::ApplyLocalCommands) as
  // well as at the start of each. what a click orders for everyone, turning
  // the selection, goes back on CommandQueue as a FaceTowardsCommand
  std::unique_ptr<CommandInbox> LocalQueue;

  // applies everything queued on LocalQueue so far. world thread only
  void ApplyLocalCommands();
  // whether ApplyLocalCommands has anything to do: a command, or a road
  // preview still being searched for. not while the world thread is running
  bool HasLocalWork() const {
    return !LocalQueue->Empty() || !RoadPreviews.empty();
  }

  // how the simulation is wired to the rest of the game (SimulationLinks.h):
  // the built globe, and each player's inbox. any thread may queue here;
  // ApplyQueuedCommands dispatches it first, on the world thread
  std::unique_ptr<EventQueue> LinkInbox;
  // what LinkInbox's events are published on, on the world thread. the owner
  // of the factory subscribes here for what only it holds of a match, as the
  // factory does for what it holds (WorldManager)
  std::unique_ptr<EventBus> LinkBus;

  // dispatches LinkInbox, then takes everything queued on CommandQueue so far
  // and applies it, sorted by (tick, player, sequence) - see CommandInbox,
  // then LocalQueue's. world thread only
  void ApplyQueuedCommands();

  // dispatches LinkInbox, then applies Commands in the order given, then
  // LocalQueue's. how a tick runs in lockstep, where the commands are every
  // peer's (Lockstep.h) rather than this inbox's. world thread only
  void ApplyCommands(const std::vector<QueuedCommand>& Commands);

  // applies one command now, on this thread. world thread only
  void Apply(const SimCommand& Command);

 private:
  // the render queue and globe this factory was handed (SimulationLinks.h)
  SimulationLinks Links;

  Pathfinder::RegionCache Regions;

  EntityCatalogue Catalogue;

  ErrorReporter* ParentReporter;

  entt::registry* RegistryToUse = nullptr;

  // the select commands (WorldEvent.h). each changes SelectedComponent
  // and posts the player a SelectionResult
  void SelectAtCursor(const SelectAtCursorCommand& Command);
  void SelectInBox(const SelectInBoxCommand& Command);
  void ClearSelection(const ClearSelectionCommand& Command);
  // the entity whose banner a click on a viewport lands on, or null
  entt::entity BannerUnder(
      const SelectAtCursorCommand::ScreenPoint& Screen) const;

  // drops PlayerId's preview searches and hides their preview line
  void CancelPathPreview(const CancelPathPreviewCommand& Command);

  void OnGlobeBuilt(const GlobeBuiltEvent& Event);
  void OnRegisterPlayerInbox(const RegisterPlayerInboxEvent& Event);

  // each player's instance inbox, from RegisterPlayerInboxEvent. world
  // thread only, like everything below
  std::unordered_map<int, EventQueue*> PlayerInboxes;

  // sends PlayerId a SelectionResultEvent, or holds it until their inbox is
  // registered
  void PostSelectionResult(int PlayerId, SelectionResult Result);
  // results for players with no inbox yet, oldest first
  std::unordered_map<int, std::vector<SelectionResult>> HeldResults;
  // the most results held for a player with no inbox. each carries the whole
  // selection, so only the oldest click's ground is lost when one is dropped
  static constexpr std::size_t kMaxHeldResults = 32;

  // this tick's production, by player, until SendUnitProgress. a player with
  // no inbox yet keeps theirs summed here, one float however long it waits
  std::unordered_map<int, float> PendingUnitProgress;

  // what SendCityPopulations last sent each player
  std::unordered_map<int, CityPopulationEvent> SentPopulations;
  // and SendCityResources
  std::unordered_map<int, CityResourcesEvent> SentStocks;
  // and SendCityProjects
  std::unordered_map<int, CityProjectsEvent> SentProjects;
  // and SendCityBuildings
  std::unordered_map<int, CityBuildingsEvent> SentBuildings;
  // and SendCaravans
  std::unordered_map<int, CaravanEvent> SentCaravans;
  // and SendMoney
  std::unordered_map<int, MoneyEvent> SentMoney;

  // each player's city on their management tab: the one they selected first
  std::unordered_map<int, entt::entity> TabCities() const;
  // Now to PlayerId, unless Sent says it is what they were last sent
  template <typename Event>
  void SendIfChanged(int PlayerId, const Event& Now,
                     std::unordered_map<int, Event>* Sent);

  // hands out SelectedComponent::Order
  uint64_t NextSelectionOrder = 0;

  // add Entity to PlayerId's selection / take it out, along with the
  // selected tint on the render side
  void Select(entt::entity Entity, int PlayerId);
  void Unselect(entt::entity Entity);
  void UnselectAllOf(int PlayerId);

  // orders PlayerId's selected units to look at a world point: what a click
  // that didn't land on one of their own means. queued on CommandQueue, as
  // an order every machine of a match carries out (FaceTowardsCommand)
  void OrderSelectionToFace(int PlayerId, const Vec3& Point);
  void FaceTowards(const FaceTowardsCommand& Command);

  void MoveUnit(const MoveUnitCommand& Event);

  void PreviewPath(const PreviewPathCommand& Event);

  // resolves the tile-graph start/goal for a move (real or preview) given
  // the unit's current position and a destination world position - shared
  // by MoveUnit and PreviewPath since both need the
  // identical lookup. empty when there is no globe yet
  std::optional<std::pair<uint32_t, uint32_t>> ResolveMoveTiles(
      const Vec3& StartWorldPos, const Vec3& DestinationWorldPos);

  void TryDestroyEntity(const DestroyEntityCommand& Event);
  void StartCityProject(const StartCityProjectCommand& Command);
  void FundBuilding(const FundBuildingCommand& Command);
  void BuyShares(const BuySharesCommand& Command);
  void BuildRoad(const BuildRoadCommand& Command);
  void PreviewRoad(const PreviewRoadCommand& Command);
  void FoundVillage(const FoundVillageCommand& Command);
  void PreviewSettlement(const PreviewSettlementCommand& Command);

  // a settlement on the ground at a position: where its zone would stand,
  // for Capacity people, and what is wrong with it, if anything
  struct SettlementSite {
    PlacementProblem Problem = PlacementProblem::None;
    uint32_t Tile = InvalidTileID;
    BiomeType Biome = BiomeType::Ocean;
    Vec3 Up = Vec3::UnitY();
    ZoneFit Fit;
    int32_t Capacity = 0;
    // a village's: the city founding it, null for NoCity, its blueprint, and
    // the people it starts with, by class
    entt::entity Parent = entt::null;
    const EntityBlueprint* Blueprint = nullptr;
    ClassCounts Settlers{};
  };
  // a village of PlayerId's tab city, by the rules FoundVillageCommand
  // names, all but whether the ground suits the specialisation chosen
  SettlementSite SurveyVillage(int PlayerId, const Vec3& At) const;
  // whether a zone at Fit would overlap a settlement's
  bool OnSettlement(const ZoneFit& Fit) const;
  // a city of Blueprint, by the rules of SpawnBlueprintCommand
  SettlementSite SurveyCity(int PlayerId, const EntityBlueprint& Blueprint,
                            const Vec3& At) const;
  // each good Blueprint's buildings could make on some ground, in the
  // catalogue's order, and how much of it they could on the ground at Site
  std::vector<PlacementResource> ResourcesAt(const EntityBlueprint& Blueprint,
                                             const SettlementSite& Site) const;
  // a city of Blueprint (a city archetype) for PlayerId, as the wheel places
  // one, named Name
  SpawnCityCommand CityFrom(const EntityBlueprint& Blueprint,
                            const std::string& NodeName,
                            const std::string& EntityName,
                            const Vec3& Position, const Vec3& Up,
                            int PlayerId, const std::string& Name) const;

  // a road the player's tab city could lay: where its way starts and ends,
  // the ground it can cross, and the tiles after its start
  struct RoadPlan {
    CityRoadsComponent* Roads;
    CityBuildingsComponent* Buildings;
    uint32_t Start;
    uint32_t Goal;
    BiomeMask Ground;
    std::vector<uint32_t> Path = {};
    // the player's other city the road ends at, if it does, and its own
    // tile: it lays the second half of the way (SplitRoad)
    CityRoadsComponent* PartnerRoads = nullptr;
    CityBuildingsComponent* PartnerBuildings = nullptr;
    uint32_t PartnerStart = 0;
  };
  // one city's half of a planned road, with what laying it costs: only the
  // tiles with no road yet are charged
  struct RoadShare {
    CityRoadsComponent* Roads;
    CityBuildingsComponent* Buildings;
    uint32_t From;
    std::vector<uint32_t> Path;
    bool Joins = false;
    uint32_t Join = 0;
    int32_t Points = 0;
    int64_t Price = 0;
  };
  // the shares the plan is laid in, its path moved into them
  std::vector<RoadShare> QuoteRoad(RoadPlan* Plan);
  // none if the city can't lay it: see BuildRoadCommand
  std::optional<RoadPlan> FindRoadEnds(int PlayerId, const Vec3& To,
                                       bool Report);
  std::optional<RoadPlan> PlanCityRoad(int PlayerId, const Vec3& To);

  // a player's road preview: the search under way, if there is one, and the
  // place asked for since. it is searched for a budget at a time, as units'
  // path previews are, so it can't hold up a tick
  struct RoadPreview {
    std::optional<Vec3> Next;
    std::optional<AStarState> Search;
    // what Search is for, and how many expansions it has left
    Vec3 Position;
    uint32_t Start = InvalidTileID;
    uint32_t Goal = InvalidTileID;
    BiomeMask Ground = 0;
    int Expansions = 0;
  };
  std::map<int, RoadPreview> RoadPreviews;
  void AdvanceRoadPreviews();
  void AdvanceRoadPreview(int PlayerId, RoadPreview* Preview, int Budget);
  void AnswerRoadPreview(int PlayerId, const Vec3& Position,
                         std::optional<RoadPlan> Plan);
  // the buildings of PlayerId's tab city, if they own it
  CityBuildingsComponent* OwnTabBuildings(int PlayerId);
};
