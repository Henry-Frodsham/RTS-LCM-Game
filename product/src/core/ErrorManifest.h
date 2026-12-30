// Copyright (c) 2025 Henry Frodsham
#pragma once
#include <SDL3/SDL.h>
#include <fmt/format.h>

#include <array>
#include <string>
#include <unordered_map>
#include <utility>

// 5 level system, stores how "serious" an error is
enum ErrorLevel : uint16_t {
  TRACE = 0,
  DEBUG = 1,
  INFO = 2,
  WARNING = 3,  // unexpected event but not critical
  ERR = 4,      // unexpected event but recoverable
  FATAL = 5     // unexpected event and unrecoverable
};

// codes unique to an error, first digit denotes severity. from range 0000 -
// 5000
enum ErrorCode : uint32_t {
  // trace
  // debug
  // info
  RENDER_WINDOW_CLOSED = 2001,
  SDL_DEAD_DEVICE_ID = 2002,
  SDL_HANDLER_ID_SUCCESS = 2003,
  SDL_HANDLER_NEW_REG = 2004,
  SDL_NO_CONNECTED_CONTROLLERS = 2005,
  SDL_CONTROLLER_DISCONNECT = 2006,
  SDL_CONTOLLER_CONNECT = 2007,
  NO_CUSTOM_JSON = 2008,
  NET_LOBBY_PROGRESS = 2009,
  // warning
  BAD_SDL_ID_ON_REQUEST = 3001,
  NET_DISCOVERY_FAILED = 3002,
  // error
  UNSET_INPUT_LISTENER_QUEUE = 4001,
  SDL_CONTROLLER_FAILED_INIT = 4002,
  MATERIAL_NOT_FOUND = 4003,
  OVERLAY_NOT_FOUND = 4004,
  ELEMENT_NOT_FOUND = 4005,
  JSON_PARSE_ERROR = 4006,
  JSON_FILE_NOT_FOUND = 4007,
  JSON_UNOPENED_FILE = 4008,
  CUSTOM_JSON_VALUE_FAILURE = 4009,
  JSON_WRITE_ERROR = 4010,
  SCENE_NODE_DOESNT_EXIST = 4012,
  INSTANCE_REQUEST_NO_DEVICE = 4013,
  BAD_VIEWPORT_CONTROL_REQUEST = 4014,
  ATTEMPT_TO_ASSIGN_VIEWPORT_TO_UNSET_OVERLAY = 4015,
  ATTEMPT_ASSIGN_OVERLAY_TO_UNSET_VIEWPORT = 4016,
  INVALID_ORDER_OF_OPERATIONS = 4017,
  ILLEGAL_OVERLAY_COMMAND = 4018,
  OVERLAY_MISSING_INFO = 4019,
  CALLBACK_FAILED = 4020,
  ATTACK_LOGIC_FAILED = 4024,
  PATH_INVALID_TILE = 4025,
  PATH_DESTINATION_UNREACHABLE = 4026,
  CONFIG_VALUE_OUT_OF_RANGE = 4027,
  GLOBE_GENERATION_FAILED = 4028,
  WORLD_TICK_FAILED = 4029,
  MESH_LOAD_FAILED = 4030,
  BLUEPRINTS_FAILED_LOAD = 4031,
  UNKNOWN_BLUEPRINT = 4032,
  UI_LIBRARY_MESSAGE = 4033,
  NET_START_FAILED = 4034,
  NET_LOBBY_FAILED = 4035,
  NET_BAD_MESSAGE = 4036,
  NET_PEER_LEFT = 4037,
  NET_DESYNC = 4038,
  NET_BAD_OPTIONS = 4039,
  NET_MATCH_ENDED = 4040,
  UI_GROUP_MEMBER_INVALID = 4041,
  STATE_WATCH_WRITE_FAILED = 4042,
  DEPOSITS_FAILED_LOAD = 4043,
  ROAD_NO_CITY = 4044,
  ROAD_NOTHING_TO_BUILD = 4045,
  ROAD_UNAFFORDABLE = 4046,
  ROAD_CONFIRM_NOT_PENDING = 4047,
  ROAD_CONFIRM_CLICKED_THROUGH = 4048,
  OVERLAY_MIRROR_DRIFT = 4049,
  VILLAGE_NO_CITY = 4050,
  VILLAGE_NO_SLOT = 4051,
  VILLAGE_BAD_SITE = 4052,
  VILLAGE_TOO_FAR = 4053,
  VILLAGE_CROWDED = 4054,
  VILLAGE_NO_SETTLERS = 4055,
  VILLAGE_UNAFFORDABLE = 4056,
  CITY_CROWDED = 4057,
  // fatal
  RENDERER_FAILED_INIT = 5001,
  SDL_FAILED_INIT = 5002,
  SDL_FAILED_WINDOW = 5003,
  OVERLAY_UNITIALISED = 5004,
  JSON_FAILURE = 5005,
  DEFAULT_JSON_VALUE_FAILURE = 5006,
  JSON_VALUE_MISSING_KEYS = 5007,
  TRANSLATOR_NO_DEVICE = 5008,
  IDENTICAL_OVERLAY = 5009,
  UNRECOGNISED = 5999
};

// general information on an error
struct Error {
  ErrorCode Code;
  ErrorLevel Level;
  std::string Message;
  std::string Origin;

  Error(ErrorCode ECode, ErrorLevel ELevel, std::string EMessage,
        std::string EOrigin)
      : Code(ECode), Level(ELevel), Message(EMessage), Origin(EOrigin) {}
};

// stores a list of known potential errors, along with information for the end
// user
namespace ErrorDetail {
const std::unordered_map<ErrorCode, Error> ErrorManifest = {
    // trace
    // debug
    // info
    {ErrorCode::RENDER_WINDOW_CLOSED,
     {ErrorCode::RENDER_WINDOW_CLOSED, ErrorLevel::INFO,
      "The render window has closed, exiting.", "RenderSystem"}},

    {ErrorCode::SDL_HANDLER_ID_SUCCESS,
     {ErrorCode::SDL_HANDLER_ID_SUCCESS, ErrorLevel::INFO,
      "device succesfully reconnected", "InputListener"}},

    {ErrorCode::SDL_HANDLER_NEW_REG,
     {ErrorCode::SDL_HANDLER_NEW_REG, ErrorLevel::INFO,
      "A new device has succesfully be registered", "InputListener"}},

    {ErrorCode::SDL_NO_CONNECTED_CONTROLLERS,
     {ErrorCode::SDL_NO_CONNECTED_CONTROLLERS, ErrorLevel::INFO,
      "there currently arent any controllers recognised by SDL.",
      "InputListener"}},

    {ErrorCode::SDL_CONTROLLER_DISCONNECT,
     {ErrorCode::SDL_CONTROLLER_DISCONNECT, ErrorLevel::INFO,
      "a controller was disconnected.", "InputListener"}},

    {ErrorCode::SDL_CONTOLLER_CONNECT,
     {ErrorCode::SDL_CONTOLLER_CONNECT, ErrorLevel::INFO,
      "a new controller was connected", "InputListener"}},

    {ErrorCode::NO_CUSTOM_JSON,
     {ErrorCode::NO_CUSTOM_JSON, ErrorLevel::INFO,
      "no custom config was found, continuing and using default",
      "ConfigManager"}},
    {ErrorCode::NET_LOBBY_PROGRESS,
     {ErrorCode::NET_LOBBY_PROGRESS, ErrorLevel::INFO,
      "setting up the match", "Network"}},

    // warning
    {ErrorCode::BAD_SDL_ID_ON_REQUEST,
     {ErrorCode::BAD_SDL_ID_ON_REQUEST, ErrorLevel::WARNING,
      "a dead SDL ID was used when requesting an input device",
      "InputListener"}},
    {ErrorCode::NET_DISCOVERY_FAILED,
     {ErrorCode::NET_DISCOVERY_FAILED, ErrorLevel::WARNING,
      "games on this network can't be listed or found, but can still be "
      "joined by address",
      "Network"}},

    {ErrorCode::SDL_DEAD_DEVICE_ID,
     {ErrorCode::SDL_DEAD_DEVICE_ID, ErrorLevel::WARNING,
      "a dead SDL ID was used when requesting an input device",
      "InputListener"}},
    // error
    {ErrorCode::UNSET_INPUT_LISTENER_QUEUE,
     {ErrorCode::UNSET_INPUT_LISTENER_QUEUE, ErrorLevel::ERR,
      "An input device has no associated listener Queue", "InputListener"}},

    {ErrorCode::SDL_CONTROLLER_FAILED_INIT,
     {ErrorCode::SDL_CONTROLLER_FAILED_INIT, ErrorLevel::ERR,
      "a controller failed init", "InputListener"}},

    {ErrorCode::MATERIAL_NOT_FOUND,
     {ErrorCode::MATERIAL_NOT_FOUND, ErrorLevel::ERR,
      "a requested material was not found", "Generic"}},

    {ErrorCode::OVERLAY_NOT_FOUND,
     {ErrorCode::OVERLAY_NOT_FOUND, ErrorLevel::ERR,
      "unfound overlay name in overlay event", "OverlayController"}},

    {ErrorCode::ELEMENT_NOT_FOUND,
     {ErrorCode::ELEMENT_NOT_FOUND, ErrorLevel::ERR,
      "unfound overlay element in overlay edit event", "OverlayController"}},

    {ErrorCode::JSON_FILE_NOT_FOUND,
     {ErrorCode::JSON_FILE_NOT_FOUND, ErrorLevel::ERR,
      "a json file wasnt found at the specified location", "ConfigManager"}},

    {ErrorCode::JSON_PARSE_ERROR,
     {ErrorCode::JSON_PARSE_ERROR, ErrorLevel::ERR,
      "a json file contains invalid syntax", "ConfigManager"}},

    {ErrorCode::JSON_UNOPENED_FILE,
     {ErrorCode::JSON_UNOPENED_FILE, ErrorLevel::ERR,
      "a json file was unable to be opened", "ConfigManager"}},

    {ErrorCode::CUSTOM_JSON_VALUE_FAILURE,
     {ErrorCode::CUSTOM_JSON_VALUE_FAILURE, ErrorLevel::ERR,
      "a custom value couldnt be retrieved from the requested key",
      "ConfigManager"}},

    {ErrorCode::JSON_WRITE_ERROR,
     {ErrorCode::JSON_WRITE_ERROR, ErrorLevel::ERR,
      "a json file couldnt be written to", "ConfigManager"}},

    {ErrorCode::SCENE_NODE_DOESNT_EXIST,
     {ErrorCode::SCENE_NODE_DOESNT_EXIST, ErrorLevel::ERR,
      "the requested scene node didnt exist", "RenderSystem"}},

    {ErrorCode::INSTANCE_REQUEST_NO_DEVICE,
     {ErrorCode::INSTANCE_REQUEST_NO_DEVICE, ErrorLevel::ERR,
      "creating a new instance failed because the request didnt contain a "
      "valid device",
      "InstanceOverseer"}},

    {ErrorCode::BAD_VIEWPORT_CONTROL_REQUEST,
     {ErrorCode::BAD_VIEWPORT_CONTROL_REQUEST, ErrorLevel::ERR,
      "a request made by an instance thread to control their viewport was "
      "invalid",
      "InstanceOverseer"}},

    {ErrorCode::ATTEMPT_ASSIGN_OVERLAY_TO_UNSET_VIEWPORT,
     {ErrorCode::ATTEMPT_ASSIGN_OVERLAY_TO_UNSET_VIEWPORT, ErrorLevel::ERR,
      "couldnt draw an overlay over its device's viewport because the device "
      "controls none",
      "OverlayController"}},

    {ErrorCode::ATTEMPT_TO_ASSIGN_VIEWPORT_TO_UNSET_OVERLAY,
     {ErrorCode::ATTEMPT_TO_ASSIGN_VIEWPORT_TO_UNSET_OVERLAY, ErrorLevel::ERR,
      "couldnt assign an viewport to an overlay because the viewport was a "
      "nullptr",
      "OverlayController"}},
    {ErrorCode::INVALID_ORDER_OF_OPERATIONS,
     {ErrorCode::INVALID_ORDER_OF_OPERATIONS, ErrorLevel::ERR,
      "A chain transaction has executed in the wrong order, requesting a "
      "resource before it was available",
      "General"}},
    {ErrorCode::OVERLAY_MISSING_INFO,
     {ErrorCode::OVERLAY_MISSING_INFO, ErrorLevel::ERR,
      "an overlay is missing info, does it exist?", "OverlayController"}},
    {ErrorCode::ILLEGAL_OVERLAY_COMMAND,
     {ErrorCode::ILLEGAL_OVERLAY_COMMAND, ErrorLevel::ERR,
      "an overlay command was malformed, so it was ignored",
      "OverlayController"}},
    {ErrorCode::CALLBACK_FAILED,
     {ErrorCode::CALLBACK_FAILED, ErrorLevel::ERR,
      "An Overlay's interaction callback failed", "OverlayController"}},
    {ErrorCode::ATTACK_LOGIC_FAILED,
     {ErrorCode::ATTACK_LOGIC_FAILED, ErrorLevel::ERR,
      "Failed to attack a nearby entity due to an unknown error",
      "WorldManager"}},
    {ErrorCode::CALLBACK_FAILED,
     {ErrorCode::CALLBACK_FAILED, ErrorLevel::ERR,
      "An Overlay's interaction callback failed", "OverlayController"}},
    {ErrorCode::PATH_INVALID_TILE,
     {ErrorCode::PATH_INVALID_TILE, ErrorLevel::ERR,
      "Could not resolve a valid tile for the start or destination of a "
      "move order",
      "Pathfinding"}},
    {ErrorCode::PATH_DESTINATION_UNREACHABLE,
     {ErrorCode::PATH_DESTINATION_UNREACHABLE, ErrorLevel::ERR,
      "Exhausted the search without finding a path to the destination",
      "Pathfinding"}},
    {ErrorCode::CONFIG_VALUE_OUT_OF_RANGE,
     {ErrorCode::CONFIG_VALUE_OUT_OF_RANGE, ErrorLevel::ERR,
      "a config value was read successfully but is not one that can be "
      "applied, so the setting has been left as it was",
      "ConfigManager"}},
    {ErrorCode::GLOBE_GENERATION_FAILED,
     {ErrorCode::GLOBE_GENERATION_FAILED, ErrorLevel::ERR,
      "the worker building the globe did not finish, so there is no world to "
      "enter",
      "GlobeInterface"}},

    {ErrorCode::WORLD_TICK_FAILED,
     {ErrorCode::WORLD_TICK_FAILED, ErrorLevel::ERR,
      "a simulation tick threw, and the rest of it was skipped",
      "WorldManager"}},
    {ErrorCode::MESH_LOAD_FAILED,
     {ErrorCode::MESH_LOAD_FAILED, ErrorLevel::ERR,
      "a mesh could not be loaded, nothing is drawn with it",
      "RenderSystem"}},
    {ErrorCode::BLUEPRINTS_FAILED_LOAD,
     {ErrorCode::BLUEPRINTS_FAILED_LOAD, ErrorLevel::ERR,
      "the entity blueprints could not be read, so nothing can be placed",
      "WorldManager"}},
    {ErrorCode::UNKNOWN_BLUEPRINT,
     {ErrorCode::UNKNOWN_BLUEPRINT, ErrorLevel::ERR,
      "a spawn named a blueprint the catalogue has none of",
      "ECSHelper"}},
    {ErrorCode::UI_LIBRARY_MESSAGE,
     {ErrorCode::UI_LIBRARY_MESSAGE, ErrorLevel::ERR,
      "RmlUi reported a problem", "RmlUi"}},
    {ErrorCode::NET_START_FAILED,
     {ErrorCode::NET_START_FAILED, ErrorLevel::ERR,
      "the network could not be started", "Network"}},
    {ErrorCode::NET_LOBBY_FAILED,
     {ErrorCode::NET_LOBBY_FAILED, ErrorLevel::ERR,
      "the match could not be joined or filled", "Network"}},
    {ErrorCode::NET_BAD_MESSAGE,
     {ErrorCode::NET_BAD_MESSAGE, ErrorLevel::ERR,
      "a network message could not be read, and was dropped", "Network"}},
    {ErrorCode::NET_PEER_LEFT,
     {ErrorCode::NET_PEER_LEFT, ErrorLevel::ERR,
      "a machine left the match, and the game goes on without it",
      "Network"}},
    {ErrorCode::NET_DESYNC,
     {ErrorCode::NET_DESYNC, ErrorLevel::ERR,
      "this game has fallen out of step with another machine's", "Network"}},
    {ErrorCode::NET_BAD_OPTIONS,
     {ErrorCode::NET_BAD_OPTIONS, ErrorLevel::ERR,
      "the network options on the command line could not be read",
      "Network"}},
    {ErrorCode::NET_MATCH_ENDED,
     {ErrorCode::NET_MATCH_ENDED, ErrorLevel::ERR,
      "the match can't go on, so this machine's game has stopped",
      "Network"}},
    {ErrorCode::DEPOSITS_FAILED_LOAD,
     {ErrorCode::DEPOSITS_FAILED_LOAD, ErrorLevel::ERR,
      "the resource deposits could not be read, so the map has none",
      "GlobeInterface"}},
    {ErrorCode::UI_GROUP_MEMBER_INVALID,
     {ErrorCode::UI_GROUP_MEMBER_INVALID, ErrorLevel::ERR,
      "a grouped bound box was given a member that isn't in its overlay, so "
      "it is drawn without it",
      "OverlayController"}},
    {ErrorCode::STATE_WATCH_WRITE_FAILED,
     {ErrorCode::STATE_WATCH_WRITE_FAILED, ErrorLevel::ERR,
      "the game state could not be written for a watcher, and is tried "
      "again later",
      "StateWatch"}},
    {ErrorCode::ROAD_NO_CITY,
     {ErrorCode::ROAD_NO_CITY, ErrorLevel::ERR,
      "a road was ordered but the player has no selected city of their own "
      "that can lay it",
      "ECSHelper"}},
    {ErrorCode::ROAD_NOTHING_TO_BUILD,
     {ErrorCode::ROAD_NOTHING_TO_BUILD, ErrorLevel::ERR,
      "a road was ordered along a path that is already all road, so nothing "
      "was ordered",
      "ECSHelper"}},
    {ErrorCode::ROAD_UNAFFORDABLE,
     {ErrorCode::ROAD_UNAFFORDABLE, ErrorLevel::ERR,
      "a road was ordered that the player cannot afford, so nothing was "
      "ordered",
      "ECSHelper"}},
    {ErrorCode::ROAD_CONFIRM_NOT_PENDING,
     {ErrorCode::ROAD_CONFIRM_NOT_PENDING, ErrorLevel::ERR,
      "the road CONFIRM button was pressed with no road waiting to be "
      "confirmed, so nothing was ordered",
      "InteractionWheel"}},
    {ErrorCode::ROAD_CONFIRM_CLICKED_THROUGH,
     {ErrorCode::ROAD_CONFIRM_CLICKED_THROUGH, ErrorLevel::ERR,
      "the click on the road CONFIRM button also reached the world behind it "
      "and picked there",
      "PlayerGeneralControl"}},
    {ErrorCode::OVERLAY_MIRROR_DRIFT,
     {ErrorCode::OVERLAY_MIRROR_DRIFT, ErrorLevel::ERR,
      "an overlay element is drawn differently from the model",
      "OverlayMirror"}},
    {ErrorCode::VILLAGE_NO_CITY,
     {ErrorCode::VILLAGE_NO_CITY, ErrorLevel::ERR,
      "a village was ordered but the player has no selected city of their "
      "own that can found one, so none was founded",
      "ECSHelper"}},
    {ErrorCode::VILLAGE_NO_SLOT,
     {ErrorCode::VILLAGE_NO_SLOT, ErrorLevel::ERR,
      "a village was ordered for a city that has all the villages it may "
      "have, so none was founded",
      "ECSHelper"}},
    {ErrorCode::VILLAGE_BAD_SITE,
     {ErrorCode::VILLAGE_BAD_SITE, ErrorLevel::ERR,
      "a village was ordered on ground its specialisation can't stand on, "
      "or whose zone would be in the sea, so none was founded",
      "ECSHelper"}},
    {ErrorCode::VILLAGE_TOO_FAR,
     {ErrorCode::VILLAGE_TOO_FAR, ErrorLevel::ERR,
      "a village was ordered too far from its city, so none was founded",
      "ECSHelper"}},
    {ErrorCode::VILLAGE_CROWDED,
     {ErrorCode::VILLAGE_CROWDED, ErrorLevel::ERR,
      "a village was ordered on ground another settlement already stands "
      "on, so none was founded",
      "ECSHelper"}},
    {ErrorCode::VILLAGE_NO_SETTLERS,
     {ErrorCode::VILLAGE_NO_SETTLERS, ErrorLevel::ERR,
      "a village was ordered from a city without the heads to settle it, "
      "so none was founded",
      "ECSHelper"}},
    {ErrorCode::VILLAGE_UNAFFORDABLE,
     {ErrorCode::VILLAGE_UNAFFORDABLE, ErrorLevel::ERR,
      "a village was ordered that the player cannot afford, so none was "
      "founded",
      "ECSHelper"}},
    {ErrorCode::CITY_CROWDED,
     {ErrorCode::CITY_CROWDED, ErrorLevel::ERR,
      "a city was ordered too close to another city, or on ground another "
      "settlement already stands on, so none was founded",
      "ECSHelper"}},

    // fatal
    {ErrorCode::RENDERER_FAILED_INIT,
     {ErrorCode::RENDERER_FAILED_INIT, ErrorLevel::FATAL,
      "bgfx would not start on the window", "RenderSystem"}},

    {ErrorCode::SDL_FAILED_INIT,
     {ErrorCode::SDL_FAILED_INIT, ErrorLevel::FATAL, "SDL init failed",
      "RenderSystem"}},

    {ErrorCode::SDL_FAILED_WINDOW,
     {ErrorCode::SDL_FAILED_WINDOW, ErrorLevel::FATAL,
      "SDL could not make the window", "RenderSystem"}},

    {ErrorCode::OVERLAY_UNITIALISED,
     {ErrorCode::OVERLAY_UNITIALISED, ErrorLevel::FATAL,
      "attempted overlay call before OverlaySystem is initialised",
      "OverlaySystem"}},

    {ErrorCode::JSON_FAILURE,
     {ErrorCode::JSON_FAILURE, ErrorLevel::FATAL,
      "failed to load custom config and failed to load default values as a "
      "fallback",
      "ConfigManager"}},

    {ErrorCode::DEFAULT_JSON_VALUE_FAILURE,
     {ErrorCode::DEFAULT_JSON_VALUE_FAILURE, ErrorLevel::FATAL,
      "a requested key couldnt be retrieved from either default or custom json "
      "maps",
      "ConfigManager"}},

    {ErrorCode::JSON_VALUE_MISSING_KEYS,
     {ErrorCode::JSON_VALUE_MISSING_KEYS, ErrorLevel::FATAL,
      "a requested key wasnt found in either custom or default maps",
      "ConfigManager"}},

    {ErrorCode::IDENTICAL_OVERLAY,
     {ErrorCode::IDENTICAL_OVERLAY, ErrorLevel::FATAL,
      "An attempt was made to create a duplicate overlay",
      "OverlayController"}},

    {ErrorCode::UNRECOGNISED,
     {ErrorCode::UNRECOGNISED, ErrorLevel::FATAL,
      "an unrecognised error has occured",
      "APPLICATION PANIC"}}};  // NOLINT(whitespace/indent_namespace)

// get default error from manifest
inline Error CreateError(ErrorCode ECode) { return ErrorManifest.at(ECode); }

// create error with custom message
inline Error CreateError(ErrorCode ECode, std::string CustomMessage) {
  const Error& DefaultErr = ErrorManifest.at(ECode);
  return Error(ECode, DefaultErr.Level, std::move(CustomMessage),
               DefaultErr.Origin);
}
}  // namespace ErrorDetail

// handleable errors
// inherit from Error to still allow logging
// but contains extra information for error handling

struct DeadDeviceIdError : Error {
  SDL_Joystick* JoyStick;
  Sint32 SupposedId;

  DeadDeviceIdError(SDL_Joystick* Joy, Sint32 ID)
      : Error(ErrorDetail::CreateError(ErrorCode::SDL_DEAD_DEVICE_ID)),
        JoyStick(Joy),
        SupposedId(ID) {}
  DeadDeviceIdError(SDL_Joystick* Joy, Sint32 ID, std::string CustomMessage)
      : Error(ErrorDetail::CreateError(ErrorCode::SDL_DEAD_DEVICE_ID,
                                       CustomMessage)),
        JoyStick(Joy),
        SupposedId(ID) {}
};
