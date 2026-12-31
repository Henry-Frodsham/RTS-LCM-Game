# Engine Split Plan

Copyright (c) 2026 Henry Frodsham

How the reusable half of `product/src` becomes a game engine: first a library of its own inside this repository, later an open source repository the game depends on. Steps 1 to 5 are done, and so is step 7 but for the drive harness and the engine's own tests. The plan was written against 6109abd, and refreshed on 30 December 2026 against `main` at ec794d1, which has the economy milestone and the performance work (`RenderPerfPlan.md`) merged.

## 0. The outcome

- **`engine`**: a static library with no knowledge of this game. About a third of `src/` (roughly 13,000 of 38,500 lines). Meant for an MIT licence and its own repository, eventually.
- **`product`**: the game. The simulation, the globe, the game's scene, windows and rules. Depends on `engine`, never the reverse.

What decides where a file goes:

1. **Would a different game want it unchanged?** If so it is engine. "Unchanged" matters: something that is generic only after a redesign stays in the game until it has had one.
2. **Does it name anything of this game?** A city, a biome, a globe, an owner's colour, a command. Then it is game, or it is split.
3. **In doubt, it stays in the game.** Moving a file into the engine later is easy. Taking one out of a published engine breaks whoever uses it.

Nothing the player sees changes at any step, and the golden hashes in `tests/DeterminismTests.cpp` never change. A step that changes one has a bug in it.

### What the refresh changed

| Recent work | Where it goes |
|---|---|
| UI draws batched (`RmlUiRenderer`), and UI changes that change nothing skipped (`OverlayController`) | Engine. Both are inside files that were already going |
| Graphics card timing: `GpuTimings`, `ReadGpuTimings`, `SetGpuTiming`, `BgfxDebugFlags` | Engine, with the half of `RenderSystem` that stays (step 5) |
| Playing and measuring from outside: `DriveRunner`, `tools/drive.py` | Split, in a step of its own (step 6). The first plan missed it |
| `GlobeLens`, `GlobeChunks`, `vs_globe` | Game. `GlobeChunks` might move one day (section 5) |
| One movement event a tick, the list of moving units, settlement previews | Game, all in `WorldScene` (step 5) |
| `ResourceTable`, `SettlementPrompt`, the reworked wheel | Game: they show what a settlement would get from its ground |

It also corrects one thing: `NetOptions` was down as engine and is game (section 2).

## 1. What is in the way

Counting includes, `core/` looks clean and the rest nearly so. Reading the code, these are the real couplings, hardest first.

| # | Coupling | Where |
|---|---|---|
| 1 | `RenderSystem` is two things: the bgfx renderer (window, viewports, meshes, UI) and this game's scene (units, arrows, zones, roads, path and settlement previews, globe, lens) | `render/RenderSystem.*` (2,334 lines) |
| 2 | Lockstep and the session carry the game's own command type, and the match's terms are globe settings | `net/Lockstep.h`, `net/NetSession.*`, `net/CommandCodec.*` |
| 3 | One error enum and manifest for everything, `VILLAGE_CROWDED` beside `JSON_PARSE_ERROR` | `core/ErrorManifest.h` |
| 4 | The input commands the UI needs share a header with the game's own verbs | `input/ActionCommand.h`, `input/GameAction.h` |
| 5 | The camera snapshot shares a header with a ray cast at the globe, so viewports and the UI include `sim/Globe.h` | `sim/CursorRay.h` |
| 6 | Closed lists the engine would have to be edited to extend (AGENTS.md rule 3): the shader programs, the scene's colours | `render/ShaderLibrary.h`, `render/RenderColours.h` |
| 7 | Game constants in generic files: the tick length, the city tab's width, the mesh folder | `sim/SimClock.h`, `ui/UiStyle.h`, `render/MeshAsset.cpp` |
| 8 | The drive harness is a friend of `Application`, and mixes clicking and measuring with `populate`, `money` and `new_game` | `application/DriveRunner.*` (778 lines) |
| 9 | bgfx's scratch space for each frame is sized by this game's facing arrows, and the UI now draws from it too | `RenderSystem::InitGpu` |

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
| `BgfxDevice`, `BgfxInclude`, `BgfxMath`, `CameraEvent`, `MeshAsset`, `SceneLayer`, `OrbitCamera`, `ViewFrustum`, `ViewPortController`, `RmlUiBackend`, `ScreenShot`, `RenderTimings`, `ResizeEvent`, `TickInterpolation` | `GlobeInterface`, `GlobeEvent`, `GlobeChunks`, `GlobeLens`, `SceneColours`, `UnitIndicatorController`, `WorldScene` |

**Split:**
- `RenderSystem` (step 5).
- `ShaderLibrary`: the engine loads, looks up and destroys programs, and brings the UI's own (`vs_rml`, `fs_rml`). The game registers the globe, unit and owner-only programs.
- `RenderColours`: `Rgba` and `FlatColour` are engine. `OwnedUnitColour`, `kRoad`, `kHouse` and the other scene colours are game.
- `RenderEvent`: the two camera events are engine. `ScaleEntityEvent` is game.
- `varying.def.sc`: both sides need one, as every shader is compiled against it. The engine's holds what `vs_rml` and `fs_rml` use. The game's keeps `a_color1` (the lens) and the instance data.

The empty `CameraEvent.h` went in step 1. Step 3 made the one there now, which holds the camera events.

`GlobeChunks` takes nothing from the game but `VisualMeshBufferData`, yet it only works for a mesh that is roughly a sphere, so by rule 1 it stays.

### ui

| Engine | Game |
|---|---|
| The overlay system: `OverlayController`, `OverlayModel`, `OverlayMirror`, `OverlayEvent`, `OverlayInfo`, `OverlayLines`, `OverlayPies` | Every city, caravan and market window, `CityManagementTab`, `BuildingManageWindow`, `MarketListing` |
| The widgets: `UIElement`, `GenericButton`, `GenericSlider`, `GenericLoadingProgress`, `UICheckbox`, `UIDropdown`, `UILabel`, `UITextEntry`, `UINumberEntry`, `UIGroupedBoundBox`, `UIBackdrop`, `UiTable`, `ScrollBar`, `PieChart`, `LineChart`, `SelectionBox` | `PlayerUI`, `LensBar`, `InteractionWheel`, `InteractionWheelCallbackCommands`, `UnitSelection`, `UIEvent`, `ResourceTable` |
| `UiStyle`, `UiDump` | `CityNamePrompt`, `RoadPrompt`, `SettlementPrompt`, `VillagePrompt` |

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
| `NetSession`, `Lockstep`, `MatchCodec`, `ByteStream`, `LanDiscovery`, `LanBrowser`, `LobbySeats` | `NetMatch`: joins a lockstep to `WorldManager`. `CommandCodec`, `GlobeTerms`, `NetOptions` |

**Split:** `CommandCodec` (step 4). Its byte writer and reader (`ByteStream.h`), and the bundle and match messages (`MatchCodec`), are engine. Encoding each `SimCommand` is game, and so is the block of globe settings a match carries (`GlobeTerms`).

`NetOptions` is the game's whole command line (`--watch`, `--fuzz`, `--drive` and `--max-fps` beside `--host` and `--join`), and nothing else in `net/` includes it. It stays in the game's `src/net/` beside `NetMatch`, where the tests, which don't link `application/`, can reach it.

### sim

| Engine | Game |
|---|---|
| `SimClock`, `SpatialIndex` | Everything else, `Globe`, `Tile`, `Biome` and `Pathfinder` included |

**Split:** `CursorRay.h`. `CameraSnapshot`, `ScreenRect` and `ScreenBoxVolume` go to the engine's `core/CameraSnapshot.h`, being plain maths that commands carry. `CastWorldRayAtGlobe` stays, in `sim/GlobeRay.h`.

`Globe` looks like engine code and isn't, yet: its tiles hold biomes and deposits, and `Pathfinder` reads biomes and roads. The geodesic mesh alone could move once something else wants it.

### instance and application

All game but `DriveRunner`. `BaseState`, `BaseOptionState` and `ApplicationStateManager` are nearly generic, but are written against the `AppState` enum (section 5).

### the drive harness

| Engine | Game |
|---|---|
| Reading commands and answering them, recording a measure, and the commands `state`, `ui`, `click`, `key`, `move`, `wheel`, `drag`, `type`, `wait`, `measure`, `screenshot`, `speed`, `quit` | `new_game`, `populate`, `money`, `select`, `order_move`, `world` |
| `tools/drive.py` | `tools/scenarios/`, `tools/watch_state.py` |

It belongs in the engine because all it needs is there already: `FuzzInput`, the overlay model, `RenderTimings`, `PerfZones`, `SampleStats` and `ScreenShot`. Any game built on the engine would want to be played and measured without a person at the desktop. **Split:** `DriveRunner` (step 6).

## 3. Layout and builds

```
product/
  engine/
    engine.vcxproj
    CMakeLists.txt
    src/engine/{core,sim,input,net,render,ui,drive}/
    shaders/        vs_rml.sc, fs_rml.sc, varying.def.sc
    tests/          engine_tests, with a vcxproj of its own
    tools/          drive.py
  src/              the game, as now
  application/  tests/  shaders/  msvc/
```

- **Includes name the engine**: `#include "engine/core/EventBus.h"`. Both sides have a `render/`, a `ui/`, a `net/` and so on, so without the prefix it isn't clear whose a header is. It also stays right when the engine becomes an outside dependency.
- **The compiler enforces the direction.** The `engine` target's include path holds only `engine/src`, so including a game header doesn't build. That needs `$(ProductRoot)src` and FastNoiseLite moved out of `msvc/Common.props`, which gives them to every project, into the projects that want them. CMake gets the same through `target_include_directories`.
- **What an include path can't catch** is a game word in a string or a name. A pipeline stage beside the determinism guard greps `engine/src` for `City|Village|Settlement|Biome|Deposit|Globe|Caravan`.
- **The simulation may include only `engine/core` and `engine/sim`**, never `render`, `ui`, `input` or `net` (AGENTS.md rule 14). Same stage, another grep.
- **`tools/pipeline.ps1` must learn the new folder.** `Get-Sources` lints only `src application tests`, and the determinism guard reads only `src\sim` and `src\net`. Without this, moved files silently stop being checked.
- **Dependencies:** the engine takes SDL3, bgfx, RmlUi, ENet, nlohmann-json, fmt, cgltf and EnTT (for `SpatialIndex`), and the two fonts in `Vendor/`. The game alone keeps Eigen, FastNoiseLite and the thread pool. Tracy stays in `application`.

## 4. The steps

Each is one or more commits that build and pass on their own. **Moves and edits go in separate commits**, so `git log --follow` and `git blame` survive, and because this tree mixes CRLF and LF, a move commit must not touch line endings.

The economy milestone and the performance work are merged, so this can start from `main` now. Steps 3 and 5 edit files that city work also edits, and rebasing one over the other would be miserable.

### Step 1: stale includes

`input/InputDevice.h` and `sim/WorldManager.cpp` include `instance/Player.h` and use nothing from it. Remove both. `InteractionWheel.h` uses `Player` and only gets it by way of `InputDevice.h`, so it must include it itself, as must any test the build shows did the same. Delete `OverlaySystem.h` and `CameraEvent.h`.

*Done when:* nothing in `input/` or `sim/` includes `instance/`.

### Step 2: two error manifests

`Error` comes to store its code as a plain `uint32_t`, so it can hold either side's. The engine keeps `ErrorCode` and its manifest. The game gets `GameErrorCode`, its own manifest (`core/GameErrorManifest.h`) and an overload of `CreateError`. Reporting looks the same at the call site and every number stays as it is.

Game codes: 4012 to 4014, 4024 to 4026, 4028, 4029, 4031, 4032, 4042 to 4048 and 4050 to 4057. The rest are the engine's.

*Tests:* every code of each enum has an entry in its manifest, and no number is in both.

### Step 3: the small splits

One commit each, all mechanical:
- `CursorRay.h`, `ActionCommand.h` with `GameAction.h`, `RenderColours.h`, `RenderEvent.h` and `UiStyle.h`, as in section 2.
- `SimClock` and `RunTicks` take the tick's length rather than reading `kSimTickSeconds`, which stays a game constant.
- `MeshAssetPath` is given its folder rather than holding `resources/globe/mesh`.
- `"UI_Overlay_" + id`, spelled out 39 times in 25 files, becomes one function. It is the name by which the engine finds a player's overlay, so it has to be said in one place.

### Step 4: networking that doesn't know the game

- `TickBundle` carries its commands as bytes. `NetMatch` encodes them as it schedules and decodes them as it takes, then sorts by (tick, player, sequence) exactly as `Lockstep::Take` does now. That sort is what keeps every machine in step, so it moves unchanged, with its tests.
- `MatchSettings` keeps the peers, player ids and input delay. The seed, subdivisions and radius become a block of bytes the game fills and reads.
- A LAN probe also carries which game is asking (`kLanGame`, in `NetOptions.h`). Otherwise two games built on the engine would list each other's matches.
- `kLanProtocol` goes up, as the messages have changed.

One behaviour needs deciding with care: `NetSession` drops a bundle it can't decode, reported as `NET_BAD_MESSAGE`. It will no longer be able to tell. `NetMatch` finds out instead, when it takes the tick, and should end the match there with the same error, because carrying on without those commands is a desync.

*Tests:* `LockstepTests`, `NetSessionTests`, `NetMatchTests`, `CommandCodecTests`, `LanDiscoveryTests`, and a new one for a bundle whose bytes don't decode.

### Step 5: split the renderer

The largest step, and the one with real design in it. `RenderSystem` keeps the window, bgfx, the viewports, loaded meshes, RmlUi and the overlays, `RenderQueue` and its bus, timings (the graphics card's included) and screenshots. A new game class, `WorldScene`, takes everything about units, arrows, zones, roads, previews, banners, the globe and the lens. That includes what the performance work added: `MovingUnits`, `PinsStale`, `SettlementPreviews`, and the globe's chunks, colour and richness buffers.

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

1. `ShaderLibrary` takes registered programs in place of its enum, and the renderer is told (`RenderSystem::Configure`, before `Init`) the size of the per-frame scratch space (`transientVbSize`), which the game sets to today's 32 MB, and the folder meshes are in, in place of reading the game's `kMeshFolder`.
2. Move the scene's state and handlers into `WorldScene`, still owned and called directly by `RenderSystem`. Nothing but the class boundary changes. `LinksForSimulation`, `SendGlobeTo`, `AnnounceGlobe` and `GetGlobeInterface` go with it, as they are the globe's.
3. Put `SceneLayer` between them. `InstallWorldScene` makes the `WorldScene` and hands it over, before `Init`; `Application` and the tests' `main` both call it.

The camera events stay in the engine, so a viewport remembers the point its camera orbits rather than `RenderSystem` asking the globe for its centre.

`SceneLayer` shows bgfx to the game on purpose. Hiding it would mean inventing a drawing API with one user.

*Watch for:* the order inside `RenderFrame` (queue, caret, units, globe, indicators, upload, draw, snapshots) is load-bearing, and `Shutdown` must release the scene's GPU handles before bgfx stops. The performance work added three more:

- **State left set between draws.** The globe's draws keep their buffers bound from one range to the next and end with `bgfx::discard()`. `RenderSystem` should discard after every `SceneLayer::Draw` itself, so that a layer which forgets can't spoil the UI.
- **View numbers mean something.** `ReadGpuTimings` takes a viewport's first view as its scene and its second as its UI. The engine goes on handing them out, and a layer draws only to the one it is given.
- **A globe still being built.** `Shutdown` waits for it first, by destroying `GlobeInterface`. `WorldScene::ReleaseGpu` has to do the same.

*Tests:* the render, viewport, overlay, instancing and indicator tests as they are, pointed at whichever class now has the function. Compare a screenshot from `RequestScreenShot` before and after, at a fixed seed. Compare times with `drive.py bench` on `s02_globe_camera`, `s03_units`, `s07_previews` and `s09_split_screen`: `render_ms`, `gpu_scene_ms`, `gpu_ui_ms` and `ui_draws`. Measure the "before" on the day, as the figures in `RenderPerfPlan.md` were taken with another game running. Keep every `PERF_ZONE` name, or the tables won't line up.

### Step 6: split the drive harness

After step 5 and not before, because step 5 is measured with it.

- The engine's `DriveRunner` holds a table of commands by name and fills in its own. The game registers the rest. A `measure`'s `during` list and `wait` go through the same table, so they work with either side's.
- It is given what it now takes from `Application`: the `RenderSystem`, somewhere to put SDL events, and a function giving the game's part of `state` (the state's name, ticks, paused). `wait state=` compares against that name, so the engine never sees `AppState`.
- The game's commands go in `application/GameDriveCommands.*`, which take what they need, and `friend class DriveRunner` goes.
- `drive.py` is told which program to start in place of `application.exe`.

The commands, their answers and the scenario files don't change, which is the check: every scenario runs as before.

*Tests:* `DriveRunner` has none today, and needs no `Application` once this is done. An unknown command, a line that isn't JSON, a line read half written, a registered command, two commands answered in order, and a held key let go when its measure ends.

### Step 7: move the files

**Done, ahead of step 6**, which only concerns `application/`: `engine` is a project of its own, in `product.sln` and in CMake, with its shaders, and the pipeline checks the boundary. Two parts are left: `engine/src/engine/drive/` and `tools/drive.py`, which come with step 6, and `engine_tests`. Until then the engine's tests are in `product/tests/` with the game's.

No engine file included a game one, so this was `git mv`, the include prefix, the two build systems and the pipeline, a folder at a time: `core`, `sim`, `input`, `net`, `render`, `ui`, `drive`. `render` and `ui` include each other and go together.

Tests move with what they test. A test needing both sides stays with the game. The engine's tests must build without `product`, which is the real proof that the split worked.

*Done when:* `engine` and `engine_tests` build and pass alone on Windows and Linux, the pipeline passes in full with `-Full`, and Visual Studio 2022 opens and builds all of it from `product.sln`.

### Step 8: a second user

A tiny program in `engine/examples/`: a window, one mesh drawn through a `SceneLayer`, a button and a config file. Anything awkward about the engine shows up here, while changing it is still free. It is also the documentation newcomers actually read. Run it with `drive.py` in the pipeline: a click, a screenshot and a measure, with no game involved.

### Step 9: its own repository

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
- **Drawing a planet**: `GlobeChunks` and the geodesic mesh, together, if a second game ever wants a globe. `GlobeChunks` would need only positions and indices in place of `VisualMeshBufferData`.
- **`SpatialIndex::QueryRadius` reading every cell** when there are few of them, now the largest cost with four armies. It is an engine file, but the fix is deferred with combat (`RenderPerfPlan.md`) and can land on either side of the move.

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
