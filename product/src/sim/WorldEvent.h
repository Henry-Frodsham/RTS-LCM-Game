// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "engine/core/CameraSnapshot.h"
#include "sim/Biome.h"

#include <entt/entt.hpp>
#include <optional>  // NOLINT(build/include_order)
#include <string>  // NOLINT(build/include_order)
#include <unordered_map>  // NOLINT(build/include_order)
#include <utility>        // NOLINT(build/include_order)
#include <vector>         // NOLINT(build/include_order)

#include "sim/CityHousing.h"
#include "sim/CityBuildings.h"
#include "sim/CityPopulation.h"
#include "sim/CityResources.h"
#include "sim/Globe.h"
#include "sim/Roads.h"
#include "engine/core/SimMath.h"
#include "sim/UnitBanners.h"
#include "sim/WheelOption.h"

// commands asking the simulation for a new entity. each is sent once, from
// whichever thread placed it, and built whole by one handler on the world
// thread (ECSHelper::SpawnCity / SpawnUnit), so no tick ever sees an entity
// with only some of its components

// a city: an owned building that produces units
struct SpawnCityCommand {
  // labels for the render side's scene node and mesh entity, for debugging
  // only - nothing is looked up by them
  std::string NodeName;
  std::string MeshName;
  std::string EntityName;
  Vec3 InitialPosition;
  Vec3 SurfaceNormal;
  std::vector<BiomeType> AllowedBiomes;
  int UnitProdPerM;
  int PlayerId;

  // set after construction where the defaults won't do, as a blueprint
  // does (ECSHelper::SpawnFromBlueprint): what the wheel offers while it is
  // selected, and the cylinder a click picks it by. the pick defaults are the
  // bounds of resources/globe/mesh/city.gltf (0.045 x 0.027 x 0.045)
  std::vector<std::string> Trains;
  bool Destroyable = true;
  float PickRadius = 0.0225f;
  float PickHeight = 0.027f;
  // its banner, standing on top of its pick cylinder. none by default
  std::optional<BannerSpec> Banner;
  // what its founder named it, which its banner shows in place of the
  // blueprint's caption. none (empty) keeps the caption
  std::string Name;
  // who lives there to begin with, and how fast it grows. no one by default
  PopulationSpec Population;
  // the goods its market knows (EntityCatalogue::Resources), which its
  // buildings' rates are indexed by, and its buildings, capped by its land.
  // none of either by default
  std::vector<ResourceSpec> Resources;
  BuildingsSpec Buildings;
  // the most of each good it stores (CityStockComponent::Storage), and how
  // much of each it starts with, and keeps back
  int32_t Storage = kNoStorageLimit;
  int32_t StartingStock = 0;
  // the ground it stands on, which grows with its capacity, and what it can
  // build. no zone, and nothing to build, by default
  ZoneSpec Zone;
  std::vector<CityProjectSpec> Projects;
  // what roads it can build, if any (RoadSpec)
  RoadSpec Road;

  SpawnCityCommand(std::string NodeN, std::string MeshN, std::string EntN,
                   Vec3 InitP, Vec3 Sn,
                   std::vector<BiomeType> Biomes, int UPM, int Id)
      : NodeName(std::move(NodeN)),
        MeshName(std::move(MeshN)),
        EntityName(std::move(EntN)),
        InitialPosition(InitP),
        SurfaceNormal(Sn),
        AllowedBiomes(std::move(Biomes)),
        UnitProdPerM(UPM),
        PlayerId(Id) {}
};

// the player's tab city (the city they selected first) lays a road from its
// own tile to the one under Position, which its construction builds a tile at
// a time (CityRoadsComponent). nothing happens if they don't own it, it
// can't build roads, the ground or the way doesn't allow one, or they can't
// afford it
struct BuildRoadCommand {
  int PlayerId;
  Vec3 Position;
  BuildRoadCommand(int Id, const Vec3& To) : PlayerId(Id), Position(To) {}
};

// draws the road BuildRoadCommand would order, as the path preview line, and
// orders nothing. a way the city can't lay hides the line
struct PreviewRoadCommand {
  int PlayerId;
  Vec3 Position;
  PreviewRoadCommand(int Id, const Vec3& To) : PlayerId(Id), Position(To) {}
};

// draws the settlement of Blueprint (a city's or village's) the player would
// place at Position, half transparent and coloured by whether it may stand
// there (UpdateSettlementPreviewEvent), and answers with what the ground
// offers (PlacementSurveyEvent). it places nothing. with no Blueprint, takes
// the drawing away
struct PreviewSettlementCommand {
  int PlayerId;
  std::string Blueprint;
  Vec3 Position;
  PreviewSettlementCommand(int Id, std::string Name, const Vec3& At)
      : PlayerId(Id), Blueprint(std::move(Name)), Position(At) {}
};

// the player's tab city (the city they selected first) founds a village on the
// tile under Position, specialised in its village blueprint's building called
// Specialisation, paid from their treasury, and moves its first heads there
// (ECSHelper::FoundVillage). nothing happens, and why is reported, if they
// don't own it, it can found no more villages, the tile is too far, crowded,
// touches the sea or doesn't suit the specialisation, the city hasn't the
// heads to spare, or they can't afford it. the names are labels for the
// render side, as SpawnBlueprintCommand's
struct FoundVillageCommand {
  int PlayerId;
  Vec3 Position;
  std::string Specialisation;
  std::string NodeName;
  std::string EntityName;
  FoundVillageCommand(int Id, const Vec3& At, std::string Building,
                      std::string NodeN = "village",
                      std::string EntN = "village")
      : PlayerId(Id),
        Position(At),
        Specialisation(std::move(Building)),
        NodeName(std::move(NodeN)),
        EntityName(std::move(EntN)) {}
};

// the player's tab city (the city they selected first) starts the project
// its blueprint calls Project. nothing happens if they don't own it, it is
// building something already, or it can't build that. with Queue, a project
// that can't start now joins the city's queue instead, paid for as it joins,
// and starts when those before it are done
struct StartCityProjectCommand {
  int PlayerId;
  std::string Project;
  bool Queue;
  StartCityProjectCommand(int Id, std::string Name, bool Queued = false)
      : PlayerId(Id), Project(std::move(Name)), Queue(Queued) {}
};

// the player's tab city queues a level of its building called Building,
// paid for from their treasury (FundLevel). nothing happens if they don't
// own it, can't afford it, or it has no room for another level. with Open,
// nothing is paid: a level is opened to the city's investors instead, who
// fund it as they do any other (OpenLevel)
struct FundBuildingCommand {
  int PlayerId;
  std::string Building;
  bool Open;
  FundBuildingCommand(int Id, std::string Name, bool Opened = false)
      : PlayerId(Id), Building(std::move(Name)), Open(Opened) {}
};

// the player's tab city's state buys out the private owners of its building
// called Building, paid for from their treasury (BuyOut). nothing happens
// if they don't own it, it has no private owner, or they can't afford it
struct BuySharesCommand {
  int PlayerId;
  std::string Building;
  BuySharesCommand(int Id, std::string Name)
      : PlayerId(Id), Building(std::move(Name)) {}
};

// a unit: owned, fights in melee, faces a direction and walks the globe
struct SpawnUnitCommand {
  std::string NodeName;
  std::string MeshName;
  std::string EntityName;
  Vec3 InitialPosition;
  Vec3 SurfaceNormal;
  std::vector<BiomeType> AllowedBiomes;
  float Health;
  float Radius;
  float Power;
  int PlayerId;
  float MoveSpeed;

  // as SpawnCityCommand's. the pick defaults are the bounds of
  // resources/globe/mesh/unit.gltf (0.025 x 0.1 x 0.025)
  bool Destroyable = true;
  float PickRadius = 0.0125f;
  float PickHeight = 0.1f;
  std::optional<BannerSpec> Banner;

  SpawnUnitCommand(std::string NodeN, std::string MeshN, std::string EntN,
                   Vec3 InitP, Vec3 Sn,
                   std::vector<BiomeType> Biomes, float H, float R, float Pwr,
                   int Id, float MoveS)
      : NodeName(std::move(NodeN)),
        MeshName(std::move(MeshN)),
        EntityName(std::move(EntN)),
        InitialPosition(InitP),
        SurfaceNormal(Sn),
        AllowedBiomes(std::move(Biomes)),
        Health(H),
        Radius(R),
        Power(Pwr),
        PlayerId(Id),
        MoveSpeed(MoveS) {}
};

// a city or unit by blueprint (EntityBlueprints.h), from a button on the
// player's interaction wheel. the simulation checks the player may place it
// - the blueprint is one of their wheel options (ECSHelper::WheelOptionsFor)
// and allows Biome, and a city is clear of other settlements and its
// blueprint's CitySpacing from other cities - and then builds it from
// the blueprint as a SpawnCityCommand or SpawnUnitCommand would. the names are
// labels for the render side, as on those
struct SpawnBlueprintCommand {
  std::string Blueprint;
  std::string NodeName;
  std::string EntityName;
  Vec3 Position;
  Vec3 SurfaceNormal;
  BiomeType Biome;
  int PlayerId;
  // a city's name, as its founder typed it (CleanCityName tidies it). empty
  // for a unit, or a city left to its blueprint's caption
  std::string Name;
  SpawnBlueprintCommand(std::string Name, std::string NodeN, std::string EntN,
                        Vec3 Pos, Vec3 Sn, BiomeType On, int Id)
      : Blueprint(std::move(Name)),
        NodeName(std::move(NodeN)),
        EntityName(std::move(EntN)),
        Position(Pos),
        SurfaceNormal(Sn),
        Biome(On),
        PlayerId(Id) {}
};

// commands that change a player's selection. the selection is the
// simulation's (SelectedComponent), so each is applied on the world thread
// by ECSHelper, which then posts the player a SelectionResult. none carries
// anything that only means something in one process: the player is named by
// id, the units by entity

// a click: the ray from the player's camera through the cursor
// (CameraSnapshot::RayThrough), in the render side's world space. the
// simulation finds what it meets first, a selectable entity or the ground
// (ECSHelper::SelectAtCursor), and acts on it:
// - one of the player's own: it becomes the selection, or with Additive it
//   joins the selection, or leaves it if it was already in it
// - anything else, somebody else's unit or open ground: the player's
//   selection turns to face where the ray met the ground
//
// a click from a viewport carries the camera and the point on it as well
// (Screen), and a banner there (UnitBanners.h) is what it lands on, ahead of
// anything the ray meets. a bare ray has no screen to have drawn banners on
struct SelectAtCursorCommand {
  // a point on a viewport, in the 0-1 space of CameraSnapshot::RayThrough
  struct ScreenPoint {
    CameraSnapshot Camera;
    float X;
    float Y;
  };

  int PlayerId;
  SimRay Ray;
  bool Additive;
  std::optional<ScreenPoint> Screen;
  SelectAtCursorCommand(int Id, SimRay CursorRay, bool Add)
      : PlayerId(Id), Ray(CursorRay), Additive(Add) {}
  SelectAtCursorCommand(int Id, const CameraSnapshot& Camera, float X,
                        float Y, bool Add)
      : PlayerId(Id),
        Ray(Camera.RayThrough(X, Y)),
        Additive(Add),
        Screen(ScreenPoint{Camera, X, Y}) {}
};

// a finished box drag: the rectangle it swept on the player's viewport, in
// the same 0-1 space as a cursor position, corners in any order, and the
// camera it was swept with (CameraSnapshot::BoxVolume). the simulation finds
// the selectable entities inside it that are not over the globe's horizon
// (ECSHelper::SelectInBox), and the player's own among them join the
// selection, which without Additive is emptied first. a box around none of
// the player's units is how they select nothing
struct SelectInBoxCommand {
  int PlayerId;
  CameraSnapshot Camera;
  float X0, Y0, X1, Y1;
  bool Additive;
  SelectInBoxCommand(int Id, const CameraSnapshot& Snapshot, float StartX,
                     float StartY, float EndX, float EndY, bool Add)
      : PlayerId(Id),
        Camera(Snapshot),
        X0(StartX),
        Y0(StartY),
        X1(EndX),
        Y1(EndY),
        Additive(Add) {}
};

// BACK: the player is done with their selection
struct ClearSelectionCommand {
  int PlayerId;
  explicit ClearSelectionCommand(int Id) : PlayerId(Id) {}
};

// the hold-to-preview gesture has ended. any route still being searched for
// one of the player's units is dropped, and their preview line is taken off
// screen (ECSHelper::CancelPathPreview). without this a search still running
// when the button came up would finish a tick later and put the line back,
// where it stayed until the next preview
struct CancelPathPreviewCommand {
  int PlayerId;
  explicit CancelPathPreviewCommand(int Id) : PlayerId(Id) {}
};

// what the simulation tells a player after one of the commands above, or
// when a unit in their selection is destroyed (ECSHelper::DestroyEntity), as
// data rather than through a callback. sent to the player's instance inbox
// as a SelectionResultEvent (InstanceInboxEvent.h)
struct SelectionResult {
  // the player's whole selection afterwards, the longest selected first
  std::vector<entt::entity> Selection;

  // a click that met no selectable entity at all: where it met the ground,
  // in the same world space as the ray. DidHit is false otherwise, and for a
  // box, BACK or a death. the interaction wheel places new cities and units
  // here
  GlobeRayHit Ground;

  // the buttons the player's interaction wheel shows for this selection,
  // in the order it shows them (ECSHelper::WheelOptionsFor)
  std::vector<WheelOption> Options;

  // the name of the city the player's management tab is for: the longest
  // selected city in the selection. none while no city is selected
  std::optional<std::string> City;
};
