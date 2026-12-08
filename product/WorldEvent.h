// Copyright (c) 2025 Henry Frodsham
#pragma once
#include "Biome.h"

#include <entt/entt.hpp>
#include <string>  // NOLINT(build/include_order)
#include <unordered_map>  // NOLINT(build/include_order)
#include <utility>        // NOLINT(build/include_order)
#include <vector>         // NOLINT(build/include_order)

#include "CursorRay.h"
#include "Globe.h"
#include "Player.h"
#include "SimMath.h"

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
  Player* GamePlayer;
  std::vector<BiomeType> AllowedBiomes;
  int UnitProdPerM;
  int PlayerId;
  SpawnCityCommand(std::string NodeN, std::string MeshN, std::string EntN,
                   Vec3 InitP, Vec3 Sn, Player* P,
                   std::vector<BiomeType> Biomes, int UPM, int Id)
      : NodeName(std::move(NodeN)),
        MeshName(std::move(MeshN)),
        EntityName(std::move(EntN)),
        InitialPosition(InitP),
        SurfaceNormal(Sn),
        GamePlayer(P),
        AllowedBiomes(std::move(Biomes)),
        UnitProdPerM(UPM),
        PlayerId(Id) {}
};

// a unit: owned, fights in melee, faces a direction and walks the globe
struct SpawnUnitCommand {
  std::string NodeName;
  std::string MeshName;
  std::string EntityName;
  Vec3 InitialPosition;
  Vec3 SurfaceNormal;
  Player* GamePlayer;
  std::vector<BiomeType> AllowedBiomes;
  float Health;
  float Radius;
  float Power;
  int PlayerId;
  float MoveSpeed;
  SpawnUnitCommand(std::string NodeN, std::string MeshN, std::string EntN,
                   Vec3 InitP, Vec3 Sn, Player* P,
                   std::vector<BiomeType> Biomes, float H, float R, float Pwr,
                   int Id, float MoveS)
      : NodeName(std::move(NodeN)),
        MeshName(std::move(MeshN)),
        EntityName(std::move(EntN)),
        InitialPosition(InitP),
        SurfaceNormal(Sn),
        GamePlayer(P),
        AllowedBiomes(std::move(Biomes)),
        Health(H),
        Radius(R),
        Power(Pwr),
        PlayerId(Id),
        MoveSpeed(MoveS) {}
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
struct SelectAtCursorCommand {
  int PlayerId;
  SimRay Ray;
  bool Additive;
  SelectAtCursorCommand(int Id, SimRay CursorRay, bool Add)
      : PlayerId(Id), Ray(CursorRay), Additive(Add) {}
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
// data rather than through a callback. collected with
// ECSHelper::TakeSelectionResults on the player's own thread
struct SelectionResult {
  // the player's whole selection afterwards, the longest selected first
  std::vector<entt::entity> Selection;

  // a click that met no selectable entity at all: where it met the ground,
  // in the same world space as the ray. DidHit is false otherwise, and for a
  // box, BACK or a death. the interaction wheel places new cities and units
  // here
  GlobeRayHit Ground;
};
