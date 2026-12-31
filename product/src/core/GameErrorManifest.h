// Copyright (c) 2026 Henry Frodsham
#pragma once
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>

#include "engine/core/ErrorManifest.h"

// the errors only this game can have, reported as the engine's are
// (ErrorManifest.h). first digit denotes severity, and no number is in both
enum GameErrorCode : uint32_t {
  SCENE_NODE_DOESNT_EXIST = 4012,
  INSTANCE_REQUEST_NO_DEVICE = 4013,
  BAD_VIEWPORT_CONTROL_REQUEST = 4014,
  ATTACK_LOGIC_FAILED = 4024,
  PATH_INVALID_TILE = 4025,
  PATH_DESTINATION_UNREACHABLE = 4026,
  GLOBE_GENERATION_FAILED = 4028,
  WORLD_TICK_FAILED = 4029,
  BLUEPRINTS_FAILED_LOAD = 4031,
  UNKNOWN_BLUEPRINT = 4032,
  STATE_WATCH_WRITE_FAILED = 4042,
  DEPOSITS_FAILED_LOAD = 4043,
  ROAD_NO_CITY = 4044,
  ROAD_NOTHING_TO_BUILD = 4045,
  ROAD_UNAFFORDABLE = 4046,
  ROAD_CONFIRM_NOT_PENDING = 4047,
  ROAD_CONFIRM_CLICKED_THROUGH = 4048,
  VILLAGE_NO_CITY = 4050,
  VILLAGE_NO_SLOT = 4051,
  VILLAGE_BAD_SITE = 4052,
  VILLAGE_TOO_FAR = 4053,
  VILLAGE_CROWDED = 4054,
  VILLAGE_NO_SETTLERS = 4055,
  VILLAGE_UNAFFORDABLE = 4056,
  CITY_CROWDED = 4057,
};

namespace ErrorDetail {
const std::unordered_map<GameErrorCode, Error> GameErrorManifest = {
    {GameErrorCode::SCENE_NODE_DOESNT_EXIST,
     {GameErrorCode::SCENE_NODE_DOESNT_EXIST, ErrorLevel::ERR,
      "the requested scene node didnt exist", "RenderSystem"}},
    {GameErrorCode::INSTANCE_REQUEST_NO_DEVICE,
     {GameErrorCode::INSTANCE_REQUEST_NO_DEVICE, ErrorLevel::ERR,
      "creating a new instance failed because the request didnt contain a "
      "valid device",
      "InstanceOverseer"}},
    {GameErrorCode::BAD_VIEWPORT_CONTROL_REQUEST,
     {GameErrorCode::BAD_VIEWPORT_CONTROL_REQUEST, ErrorLevel::ERR,
      "a request made by an instance thread to control their viewport was "
      "invalid",
      "InstanceOverseer"}},
    {GameErrorCode::ATTACK_LOGIC_FAILED,
     {GameErrorCode::ATTACK_LOGIC_FAILED, ErrorLevel::ERR,
      "Failed to attack a nearby entity due to an unknown error",
      "WorldManager"}},
    {GameErrorCode::PATH_INVALID_TILE,
     {GameErrorCode::PATH_INVALID_TILE, ErrorLevel::ERR,
      "Could not resolve a valid tile for the start or destination of a "
      "move order",
      "Pathfinding"}},
    {GameErrorCode::PATH_DESTINATION_UNREACHABLE,
     {GameErrorCode::PATH_DESTINATION_UNREACHABLE, ErrorLevel::ERR,
      "Exhausted the search without finding a path to the destination",
      "Pathfinding"}},
    {GameErrorCode::GLOBE_GENERATION_FAILED,
     {GameErrorCode::GLOBE_GENERATION_FAILED, ErrorLevel::ERR,
      "the worker building the globe did not finish, so there is no world to "
      "enter",
      "GlobeInterface"}},
    {GameErrorCode::WORLD_TICK_FAILED,
     {GameErrorCode::WORLD_TICK_FAILED, ErrorLevel::ERR,
      "a simulation tick threw, and the rest of it was skipped",
      "WorldManager"}},
    {GameErrorCode::BLUEPRINTS_FAILED_LOAD,
     {GameErrorCode::BLUEPRINTS_FAILED_LOAD, ErrorLevel::ERR,
      "the entity blueprints could not be read, so nothing can be placed",
      "WorldManager"}},
    {GameErrorCode::UNKNOWN_BLUEPRINT,
     {GameErrorCode::UNKNOWN_BLUEPRINT, ErrorLevel::ERR,
      "a spawn named a blueprint the catalogue has none of",
      "ECSHelper"}},
    {GameErrorCode::STATE_WATCH_WRITE_FAILED,
     {GameErrorCode::STATE_WATCH_WRITE_FAILED, ErrorLevel::ERR,
      "the game state could not be written for a watcher, and is tried "
      "again later",
      "StateWatch"}},
    {GameErrorCode::DEPOSITS_FAILED_LOAD,
     {GameErrorCode::DEPOSITS_FAILED_LOAD, ErrorLevel::ERR,
      "the resource deposits could not be read, so the map has none",
      "GlobeInterface"}},
    {GameErrorCode::ROAD_NO_CITY,
     {GameErrorCode::ROAD_NO_CITY, ErrorLevel::ERR,
      "a road was ordered but the player has no selected city of their own "
      "that can lay it",
      "ECSHelper"}},
    {GameErrorCode::ROAD_NOTHING_TO_BUILD,
     {GameErrorCode::ROAD_NOTHING_TO_BUILD, ErrorLevel::ERR,
      "a road was ordered along a path that is already all road, so nothing "
      "was ordered",
      "ECSHelper"}},
    {GameErrorCode::ROAD_UNAFFORDABLE,
     {GameErrorCode::ROAD_UNAFFORDABLE, ErrorLevel::ERR,
      "a road was ordered that the player cannot afford, so nothing was "
      "ordered",
      "ECSHelper"}},
    {GameErrorCode::ROAD_CONFIRM_NOT_PENDING,
     {GameErrorCode::ROAD_CONFIRM_NOT_PENDING, ErrorLevel::ERR,
      "the road CONFIRM button was pressed with no road waiting to be "
      "confirmed, so nothing was ordered",
      "InteractionWheel"}},
    {GameErrorCode::ROAD_CONFIRM_CLICKED_THROUGH,
     {GameErrorCode::ROAD_CONFIRM_CLICKED_THROUGH, ErrorLevel::ERR,
      "the click on the road CONFIRM button also reached the world behind it "
      "and picked there",
      "PlayerGeneralControl"}},
    {GameErrorCode::VILLAGE_NO_CITY,
     {GameErrorCode::VILLAGE_NO_CITY, ErrorLevel::ERR,
      "a village was ordered but the player has no selected city of their "
      "own that can found one, so none was founded",
      "ECSHelper"}},
    {GameErrorCode::VILLAGE_NO_SLOT,
     {GameErrorCode::VILLAGE_NO_SLOT, ErrorLevel::ERR,
      "a village was ordered for a city that has all the villages it may "
      "have, so none was founded",
      "ECSHelper"}},
    {GameErrorCode::VILLAGE_BAD_SITE,
     {GameErrorCode::VILLAGE_BAD_SITE, ErrorLevel::ERR,
      "a village was ordered on ground its specialisation can't stand on, "
      "or whose zone would be in the sea, so none was founded",
      "ECSHelper"}},
    {GameErrorCode::VILLAGE_TOO_FAR,
     {GameErrorCode::VILLAGE_TOO_FAR, ErrorLevel::ERR,
      "a village was ordered too far from its city, so none was founded",
      "ECSHelper"}},
    {GameErrorCode::VILLAGE_CROWDED,
     {GameErrorCode::VILLAGE_CROWDED, ErrorLevel::ERR,
      "a village was ordered on ground another settlement already stands "
      "on, so none was founded",
      "ECSHelper"}},
    {GameErrorCode::VILLAGE_NO_SETTLERS,
     {GameErrorCode::VILLAGE_NO_SETTLERS, ErrorLevel::ERR,
      "a village was ordered from a city without the heads to settle it, "
      "so none was founded",
      "ECSHelper"}},
    {GameErrorCode::VILLAGE_UNAFFORDABLE,
     {GameErrorCode::VILLAGE_UNAFFORDABLE, ErrorLevel::ERR,
      "a village was ordered that the player cannot afford, so none was "
      "founded",
      "ECSHelper"}},
    {GameErrorCode::CITY_CROWDED,
     {GameErrorCode::CITY_CROWDED, ErrorLevel::ERR,
      "a city was ordered too close to another city, or on ground another "
      "settlement already stands on, so none was founded",
      "ECSHelper"}}};  // NOLINT(whitespace/indent_namespace)

// get default error from manifest
inline Error CreateError(GameErrorCode ECode) {
  return GameErrorManifest.at(ECode);
}

// create error with custom message
inline Error CreateError(GameErrorCode ECode, std::string CustomMessage) {
  const Error& DefaultErr = GameErrorManifest.at(ECode);
  return Error(ECode, DefaultErr.Level, std::move(CustomMessage),
               DefaultErr.Origin);
}
}  // namespace ErrorDetail
