# Engine Split Plan

Copyright (c) 2026 Henry Frodsham

How the reusable half of `product/src` becomes a game engine: first a library of its own inside this repository, later an open source repository the game depends on. This is a plan, with no code in it yet. It was written against `economy_milestone3` at 6109abd.

## 0. The outcome

- **`engine`**: a static library with no knowledge of this game. About a third of `src/` (roughly 13,000 of 36,700 lines). Meant for an MIT licence and its own repository, eventually.
- **`product`**: the game. The simulation, the globe, the game's scene, windows and rules. Depends on `engine`, never the reverse.

What decides where a file goes:

1. **Would a different game want it unchanged?** If so it is engine. "Unchanged" matters: something that is generic only after a redesign stays in the game until it has had one.
2. **Does it name anything of this game?** A city, a biome, a globe, an owner's colour, a command. Then it is game, or it is split.
3. **In doubt, it stays in the game.** Moving a file into the engine later is easy. Taking one out of a published engine breaks whoever uses it.

Nothing the player sees changes at any step, and the golden hashes in `tests/DeterminismTests.cpp` never change. A step that changes one has a bug in it.

## 1. What is in the way

Counting includes, `core/` looks clean and the rest nearly so. Reading the code, these are the real couplings, hardest first.

| # | Coupling | Where |
|---|---|---|
| 1 | `RenderSystem` is two things: the bgfx renderer (window, viewports, meshes, UI) and this game's scene (units, arrows, zones, roads, path previews, globe, lens) | `render/RenderSystem.*` (2,108 lines) |
| 2 | Lockstep and the session carry the game's own command type, and the match's terms are globe settings | `net/Lockstep.h`, `net/NetSession.*`, `net/CommandCodec.*` |
| 3 | One error enum and manifest for everything, `VILLAGE_CROWDED` beside `JSON_PARSE_ERROR` | `core/ErrorManifest.h` |
| 4 | The input commands the UI needs share a header with the game's own verbs | `input/ActionCommand.h`, `input/GameAction.h` |
| 5 | The camera snapshot shares a header with a ray cast at the globe, so viewports and the UI include `sim/Globe.h` | `sim/CursorRay.h` |
| 6 | Closed lists the engine would have to be edited to extend (AGENTS.md rule 3): the shader programs, the scene's colours | `render/ShaderLibrary.h`, `render/RenderColours.h` |
| 7 | Game constants in generic files: the tick length, the city tab's width, the mesh folder | `sim/SimClock.h`, `ui/UiStyle.h`, `render/MeshAsset.cpp` |

What is **not** in the way: the `RenderSystem::GetInstance()` calls across `ui/` and `input/`. Nearly all only post to `RenderQueue`, which the engine keeps, so if the engine's half keeps the name `RenderSystem` those calls don't change. Replacing the singleton is a separate job, and not part of this plan.

## 2. What goes where

### core

| Engine | Game |
|---|---|
| `EventBus`, `EventQueue`, `ConfigManager`, `ConfigEvent`, `ErrorReporter`, `SimMath`, `DetMath`, `PerfZones`, `FramePacer`, `FrameWatchdog`, `FuzzRandom`, `SampleStats`, `Utf8Text` | `TransformationMatrix`: only combat (`EntityInteractionEvaluator`) uses it, and it is all that needs Eigen |

**Split:** `ErrorManifest` (step 2).

### render

| Engine | Game |
|---|---|
| `BgfxDevice`, `BgfxInclude`, `MeshAsset`, `OrbitCamera`, `ViewFrustum`, `ViewPortController`, `RmlUiBackend`, `ScreenShot`, `RenderTimings`, `ResizeEvent`, `TickInterpolation` | `GlobeInterface`, `GlobeEvent`, `UnitIndicatorController` |

**Split:**
- `RenderSystem` (step 5).
- `ShaderLibrary`: the engine loads, looks up and destroys programs, and brings the UI's own (`vs_rml`, `fs_rml`). The game registers the globe, unit and owner-only programs.
- `RenderColours`: `Rgba` and `FlatColour` are engine. `OwnedUnitColour`, `kRoad`, `kHouse` and the other scene colours are game.
- `RenderEvent`: the two camera events are engine. `ScaleEntityEvent` is game.

### ui

| Engine | Game |
|---|---|
| The overlay system: `OverlayController`, `OverlayModel`, `OverlayMirror`, `OverlayEvent`, `OverlayInfo`, `OverlayLines`, `OverlayPies` | Every city, caravan and market window, `CityManagementTab`, `BuildingManageWindow`, `MarketListing` |
| The widgets: `UIElement`, `GenericButton`, `GenericSlider`, `GenericLoadingProgress`, `UICheckbox`, `UIDropdown`, `UILabel`, `UITextEntry`, `UINumberEntry`, `UIGroupedBoundBox`, `UIBackdrop`, `UiTable`, `ScrollBar`, `PieChart`, `LineChart`, `SelectionBox` | `PlayerUI`, `LensBar`, `InteractionWheel`, `InteractionWheelCallbackCommands`, `UnitSelection`, `UIEvent` |
| `UiStyle`, `UiDump` | `CityNamePrompt`, `RoadPrompt`, `VillagePrompt` |

This is the engine's largest part, about 5,300 lines, and the closest to ready: no widget includes anything of `sim/`.

**Split:** `UiStyle.h` loses `kTopBarHeight`, `kCityTabRight` and `kWindowsCentreX` to a game header, `ui/ScreenLayout.h`.
**Delete:** `OverlaySystem.h`, which is empty.

### input

| Engine | Game |
|---|---|
| `InputDevice`, `InputEvent`, `InputListener`, `SeatRoster`, `PlayerNumbering`, `SharedInputEvent`, `FrameRateAverage`, `FuzzInput`, `FuzzPads` | `GameAction`, `InputTranslator`, `Cursor`, `InputAnalyser` |

**Split:** `ActionCommand.h` and `GameAction.h`. `ActionContext`, `PressActionCommand`, `TextEdit` and `TypedTextCommand` are engine, because `OverlayController` handles them. The context, use, back, pause and drag-select commands, `InstanceAction` and the `GameAction` enum are game.

`InputTranslator` staying in the game is a judgement call. It mixes generic work (bindings, dead zones, cursor) with this game's verbs (box select, wheel, camera orbit). An engine wants the first half, but it needs actions a game can define for itself, which is a design of its own (section 5).

### net

| Engine | Game |
|---|---|
| `NetSession`, `Lockstep`, `LanDiscovery`, `LanBrowser`, `LobbySeats`, `NetOptions` | `NetMatch`: 88 lines joining a lockstep to `WorldManager` |

**Split:** `CommandCodec` (step 4). Its byte `Writer` and `Reader`, and the bundle and match messages, are engine. Encoding each `SimCommand` is game.

### sim

| Engine | Game |
|---|---|
| `SimClock`, `SpatialIndex` | Everything else, `Globe`, `Tile`, `Biome` and `Pathfinder` included |

**Split:** `CursorRay.h`. `CameraSnapshot`, `ScreenRect` and `ScreenBoxVolume` go to the engine's `core/CameraSnapshot.h`, being plain maths that commands carry. `CastWorldRayAtGlobe` stays, in `sim/GlobeRay.h`.

`Globe` looks like engine code and isn't, yet: its tiles hold biomes and deposits, and `Pathfinder` reads biomes and roads. The geodesic mesh alone could move once something else wants it.

### instance and application

All game. `BaseState`, `BaseOptionState` and `ApplicationStateManager` are nearly generic, but are written against the `AppState` enum (section 5).

## 3. Layout and builds

```
product/
  engine/
    engine.vcxproj
    CMakeLists.txt
    src/engine/{core,sim,input,net,render,ui}/
    shaders/        vs_rml.sc, fs_rml.sc, varying.def.sc
    tests/          engine_tests, with a vcxproj of its own
  src/              the game, as now
  application/  tests/  shaders/  msvc/
```

- **Includes name the engine**: `#include "engine/core/EventBus.h"`. Both sides have a `render/`, a `ui/`, a `net/` and so on, so without the prefix it isn't clear whose a header is. It also stays right when the engine becomes an outside dependency.
- **The compiler enforces the direction.** The `engine` target's include path holds only `engine/src`, so including a game header doesn't build. That needs `$(ProductRoot)src` and FastNoiseLite moved out of `msvc/Common.props`, which gives them to every project, into the projects that want them. CMake gets the same through `target_include_directories`.
- **What an include path can't catch** is a game word in a string or a name. A pipeline stage beside the determinism guard greps `engine/src` for `City|Village|Biome|Globe|Caravan`.
- **The simulation may include only `engine/core` and `engine/sim`**, never `render`, `ui`, `input` or `net` (AGENTS.md rule 14). Same stage, another grep.
- **`tools/pipeline.ps1` must learn the new folder.** `Get-Sources` lints only `src application tests`, and the determinism guard reads only `src\sim` and `src\net`. Without this, moved files silently stop being checked.
- **Dependencies:** the engine takes SDL3, bgfx, RmlUi, ENet, nlohmann-json, fmt, cgltf and EnTT (for `SpatialIndex`), and the two fonts in `Vendor/`. The game alone keeps Eigen, FastNoiseLite and the thread pool. Tracy stays in `application`.

## 4. The steps

Each is one or more commits that build and pass on their own. **Moves and edits go in separate commits**, so `git log --follow` and `git blame` survive, and because this tree mixes CRLF and LF, a move commit must not touch line endings.

Start from `main` once the economy milestone is merged. Steps 3 and 5 edit files that city work also edits, and rebasing one over the other would be miserable.

### Step 1: stale includes

`input/InputDevice.h` and `sim/WorldManager.cpp` include `instance/Player.h` and use nothing from it. Remove both. `InteractionWheel.h` uses `Player` and only gets it by way of `InputDevice.h`, so it must include it itself, as must any test the build shows did the same. Delete `OverlaySystem.h`.

*Done when:* nothing in `input/` or `sim/` includes `instance/`.

### Step 2: two error manifests

`Error` stores its code as a plain `uint32_t`. The engine keeps `ErrorCode` and its manifest. The game gets `GameErrorCode`, its own manifest and an overload of `CreateError`. Reporting looks the same at the call site and every number stays as it is.

Game codes: 4012 to 4014, 4024 to 4026, 4028, 4029, 4031, 4032, 4042 to 4048 and 4050 to 4056. The rest are the engine's.

*Tests:* every code of each enum has an entry in its manifest, and no number is in both.

### Step 3: the small splits

One commit each, all mechanical:
- `CursorRay.h`, `ActionCommand.h` with `GameAction.h`, `RenderColours.h`, `RenderEvent.h` and `UiStyle.h`, as in section 2.
- `SimClock` and `RunTicks` take the tick's length rather than reading `kSimTickSeconds`, which stays a game constant.
- `MeshAssetPath` is given its folder rather than holding `resources/globe/mesh`.
- `"UI_Overlay_" + id`, spelled out 36 times in 22 files, becomes one function. It is the name by which the engine finds a player's overlay, so it has to be said in one place.

### Step 4: networking that doesn't know the game

- `TickBundle` carries its commands as bytes. `NetMatch` encodes them as it schedules and decodes them as it takes, then sorts by (tick, player, sequence) exactly as `Lockstep::Take` does now. That sort is what keeps every machine in step, so it moves unchanged, with its tests.
- `MatchSettings` keeps the peers, player ids and input delay. The seed, subdivisions and radius become a block of bytes the game fills and reads.
- A LAN probe also carries which game is asking. Otherwise two games built on the engine would list each other's matches.
- `kLanProtocol` goes up, as the messages have changed.

One behaviour needs deciding with care: `NetSession` drops a bundle it can't decode, reported as `NET_BAD_MESSAGE`. It will no longer be able to tell. `NetMatch` finds out instead, when it takes the tick, and should end the match there with the same error, because carrying on without those commands is a desync.

*Tests:* `LockstepTests`, `NetSessionTests`, `NetMatchTests`, `CommandCodecTests`, `LanDiscoveryTests`, and a new one for a bundle whose bytes don't decode.

### Step 5: split the renderer

The largest step, and the one with real design in it. `RenderSystem` keeps the window, bgfx, the viewports, loaded meshes, RmlUi and the overlays, `RenderQueue` and its bus, timings and screenshots. A new game class, `WorldScene`, takes everything about units, arrows, zones, roads, previews, banners, the globe and the lens.

They meet at one small interface, which the engine calls and the game implements:

```cpp
class SceneLayer {
 public:
  virtual ~SceneLayer() = default;
  // subscribes to its own events on the render bus
  virtual void Listen(EventBus* RenderBus) = 0;
  virtual void OnGpuReady() = 0;
  virtual void OnViewPortCreated(ViewPortController* ViewPort) = 0;
  // once a frame, after the render queue is drained
  virtual void Update(float TickAlpha) = 0;
  virtual void Upload() = 0;
  virtual void Draw(const ViewPortController& ViewPort, bgfx::ViewId View) = 0;
  // once the frame is drawn: the camera snapshots go out here
  virtual void OnFrameDrawn() = 0;
  virtual void ReleaseGpu() = 0;
};
```

In this order, each a commit that leaves the game running:

1. `ShaderLibrary` takes registered programs in place of its enum.
2. Move the scene's state and handlers into `WorldScene`, still owned and called directly by `RenderSystem`. Nothing but the class boundary changes.
3. Put `SceneLayer` between them. `Application` makes the `WorldScene` and hands it over, before `Init`.
4. Move what is left of the game out: `LinksForSimulation`, `SendGlobeTo`, `AnnounceGlobe` and `GetGlobeInterface` go to `WorldScene`.

`SceneLayer` shows bgfx to the game on purpose. Hiding it would mean inventing a drawing API with one user.

*Watch for:* the order inside `RenderFrame` (queue, caret, units, globe, indicators, upload, draw, snapshots) is load-bearing, and `Shutdown` must release the scene's GPU handles before bgfx stops.

*Tests:* the render, viewport, overlay, instancing and indicator tests as they are, pointed at whichever class now has the function. Compare a screenshot from `RequestScreenShot` before and after, at a fixed seed, and frame times with `tools/drive.py`'s measure.

### Step 6: move the files

By now no engine file includes a game one, so this is `git mv`, the include prefix, the two build systems and the pipeline, a folder at a time: `core`, `sim`, `input`, `net`, `render`, `ui`. `render` and `ui` include each other and go together.

Tests move with what they test. A test needing both sides stays with the game. The engine's tests must build without `product`, which is the real proof that the split worked.

*Done when:* `engine` and `engine_tests` build and pass alone on Windows and Linux, the pipeline passes in full with `-Full`, and Visual Studio 2022 opens and builds all of it from `product.sln`.

### Step 7: a second user

A tiny program in `engine/examples/`: a window, one mesh drawn through a `SceneLayer`, a button and a config file. Anything awkward about the engine shows up here, while changing it is still free. It is also the documentation newcomers actually read.

### Step 8: its own repository

Not until the engine's headers have gone a milestone or two without the game forcing a change. Then:

- Wrap the engine in a namespace. `Error`, `Vec3`, `DEBUG` and `WARNING` at global scope will clash with somebody's code.
- `git subtree split` or `git filter-repo` keeps the history. Read through that history before it is made public.
- `LICENSE` (MIT suggested), the licence files of the engine's own dependencies, and the fonts' OFL.
- The game takes it as a pinned vcpkg overlay port, so AGENTS.md rule 11 holds.

## 5. Left for later, on purpose

None of these blocks the split. Each is a redesign rather than a move.

- **Input actions a game defines itself**, so the generic half of `InputTranslator` can move.
- **States without the `AppState` enum**, so `BaseState` and the options pages can move.
- **The main loop**: `Application::Loop`'s ticks on a worker, pacing and accumulator are generic, wound round this game's match, pause and test tools.
- **`RenderSystem` and `InputAnalyser` as singletons.**

## 6. What this does for modding

Less than it seems. A modder wants to add a building or a unit, not link against a renderer. That comes from the **game** side: content in data (`resources/entities/blueprints.json` and `resources/globe/deposits.json` are already most of the way there), a mod folder laid over it, and a hash of the loaded content compared in the lobby, since lockstep needs every machine to have the same rules. It needs none of the steps above and could come first.

What the engine gives is for people who want to build a different game, or contribute to the renderer, UI or networking without the game's source.

## 7. Risks

| Risk | Guard |
|---|---|
| The simulation's results change | Golden hashes, on both platforms, at every step. Moving files must not change floating point flags: `engine` gets the same `/fp:precise` and `-ffp-contract=off` |
| Step 4 breaks a match in a way tests miss | Two real instances over loopback for several minutes, with hashes compared, as well as the tests |
| Step 5 slows a frame | Measure before and after. The interface costs a handful of virtual calls a frame, so any real difference is a mistake |
| The two builds drift apart | Rule 12: `engine.vcxproj` and `engine/CMakeLists.txt` change in the same commit |
| Feature work stalls | Steps 1 to 4 are worth having even if the split stops there, and can go in between features. Step 5 is the one that wants a clear run |
