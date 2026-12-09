# Soft Restart Plan

Branch: `soft-restart` (created 2026-12-08 from `combat_direction_and_ranged`)

This plan covers the architectural limits found when coming back to the project, and the order to fix them in. It deliberately contains no code changes. Each step is meant to be done by hand, so the codebase stays understood.

---

## 0. Guiding principle

**The simulation (game logic) must know nothing about rendering, UI, input devices or networking.**

Almost every limit below traces back to the simulation being tied to Ogre (scene nodes in components, Ogre math in commands, picking done by the renderer). Once the simulation stands alone:
- the renderer becomes a part you can replace,
- local and online multiplayer become the same pipeline,
- the multi-event round trips go away.

Target layering:

```
Platform  (SDL3: window, input devices, timing)
   │
   ▼
Seats / Input  ──► Commands (plain data) ──► Simulation (EnTT, fixed tick, deterministic)
                         ▲                          │
                   Network peers                    ▼
                                             Snapshot (per tick)
                                                    │
                                   ┌────────────────┴───────────────┐
                                   ▼                                ▼
                         Renderer (bgfx)                     UI (RmlUi)
                     render-side objects per entity      one context per viewport
```

Data flows one way. Rendering and UI read snapshots. Nothing writes back into the simulation except **commands**.

---

## 1. Dependencies (vcpkg)

The current vcpkg manifest setup carries straight over. Everything recommended here is a vcpkg port (checked against `microsoft/vcpkg` master in Dec 2026):

| Port | Version on master | Notes |
|---|---|---|
| `bgfx` | 1.129.8940-496 | Default feature `multithreaded`. The `tools` feature builds `shaderc`, `texturec` and `geometryc` |
| `rmlui` | 6.3 | Default feature `freetype`. Optional: `svg`, `lottie`, `lua` |
| `sdl3` | 3.4.x | Replaces `sdl2` |
| `gamenetworkingsockets` | 1.4.x | Valve's reliable UDP networking (for later) |
| `enet` | — | Lighter alternative to GameNetworkingSockets |

Things to know:
- **Baseline:** `builtin-baseline` in `product/vcpkg.json` is pinned to an old commit. Newer ports such as `sdl3` may not exist at that commit. Move the baseline to a recent vcpkg commit, and keep `overrides` only where a version actually needs pinning.
- **bgfx shaders** must be compiled offline with `shaderc`. Use bgfx with the `tools` feature as a **host** dependency so `shaderc` is available at build time, then add a pre-build step that compiles `.sc` shaders. This fits the existing pre/post build event setup.
- **RmlUi does not render anything itself.** You implement `Rml::RenderInterface` (geometry, textures, scissor) and `Rml::SystemInterface` (time, logging). The RmlUi repo's `Backends/` folder has GL3, Vulkan and DX12 versions to use as reference. There's no bgfx backend upstream, so expect to write about 200–400 lines.
- **bgfx + SDL3:** bgfx needs the native window handle. On Windows, get it with `SDL_GetPointerProperty(SDL_GetWindowProperties(win), SDL_PROP_WINDOW_WIN32_HWND_POINTER, nullptr)` and pass it in `bgfx::Init::platformData`.
- **Remove later:** `ogre` (after step 6). `eigen3` stays only if the REA matrices still need it.

Sketch of the eventual manifest (don't apply until the step that needs each one):

```json
"dependencies": [
  "nlohmann-json", "entt", "doctest", "fmt", "eigen3",
  "bshoshany-thread-pool", "sdl3", "bgfx", "rmlui",
  { "name": "bgfx", "host": true, "features": ["tools"] }
]
```

---

## 2. Event system: where it got lazy, and the rules to keep from now on

`EventBus` and `EventQueue` themselves are fine. The problems are in how they're used.

### 2.1 Findings

**a) Too many queues (about 29 bus/queue instances).** Many are per class, and the publisher and subscriber run on the same thread, so the queue adds indirection and sometimes a frame of delay without making anything thread-safe:
- `ECSHelper::FactoryBus` / `FactoryQueue`: drained on the world thread right after `WorldQueue` (`WorldManager::update`)
- `PlayerGeneralControl::TriggerBus`: used only inside its own instance thread
- `InputTranslator` keeps three (`InputEvents`, `WaitingEvents`, `ActionBus`/`ActionQueue`)
- `InteractionWheel::ForeignNotifQueue`, `InputAnalyser::MetricBus`, `EntityInteractionEvaluator::InteractionBus`

Being fixed in step 5. The world thread is done (commit 1): its one inbox is `ECSHelper::CommandQueue`. So is the instance thread (commit 2): its one inbox is `GameInstance::LocalQueue`. So is the main thread (commit 3): its one inbox is `Application::AppQueue`. Error reporting kept a queue in every `ErrorReporter` until commit 4, which made it log on the reporting thread.

**b) Entity creation spread over many events.** `EntityTemplates::CreateAttackingGameObject` enqueues about 12 events, each holding a `shared_ptr<entt::entity>` that doesn't exist yet. The handlers then enqueue render events, and the render thread's answers (the scene node, mesh entity and facing arrow) come back as events too. `CreateAndAddOwnerShipComponent`, `OrientateAndAdditionalSetup` and `CreateAndAddFacingArrowComponent` then have to requeue themselves until those answers have been applied. (Step 2 commit 3 removed the answers and with them the requeueing: each handler now finishes in one pass.) **Fixed in step 3.** The chain was also a race: the instance thread queued its events one lock at a time while `WM.update` ran alongside it, and `EventQueue::Dispatch` takes everything queued so far, so a tick could see a unit with a position but no owner, health or range. Each entity is now one command and one handler.

**c) Memory bug in (b). Fixed, see below.** The render events used to carry `std::ref(Component.EntityNode)` (also `MeshComponent::Entity` and the facing arrow's node and object), which points into EnTT's component storage. EnTT removes components by swap-and-pop: the last component is moved into the freed slot. `WorldManager` destroys a unit mid-tick when combat kills it, so if that happened between the enqueue and `RenderQueue->Dispatch()`, the reference pointed at a different entity's component (the survivor got the dead unit's scene node), or at a slot no longer in use. Two related problems:
- **Leaked nodes.** A unit that died before its node was created sent `DestroyNodeEvent(nullptr)`. The node was then created anyway, and nothing ever destroyed it.
- **Writes from the render thread into registry storage.** This isn't a live race today, because `Application::Loop` drains the render queue in `RenderFrame` before `WM.update` is submitted. But correctness depended on that ordering, and nothing in the code said so.

What changed: render creation events carry the owner's `entt::entity` and a reply queue. The render thread answers with `SceneNodeCreatedEvent` / `OgreEntityCreatedEvent` / `FacingArrowCreatedEvent`, and `ECSHelper::Apply*` writes them into the component on the world thread, but only if `registry.valid(owner)`. `valid` checks the version too, so a recycled ID isn't mistaken for the old owner. A scene node whose owner died is sent back for destruction (its mesh and arrow go with it). The retry handlers stop when their entity is gone. Mesh attachment now looks up the parent node by name on the render side, so it no longer needs two references at once. The unused `BillboardController` / `BillboardEvent.h` (the last two `reference_wrapper` out-params) were removed. Regression tests: `tests/UnitRenderObjectTests.cpp` (was `RenderReplyTests.cpp`). Step 2 later removed the reply events entirely; see the step 2 commits in section 8.

**d) Cross-thread round trips for one player action.** A click currently goes:
1. Instance thread
2. Render thread (`StartRayTraceEvent`, because Ogre owns the scene query)
3. Callback enqueues `RayPickResult` back to the instance
4. `TrySelectEntityEvent` to the factory queue
5. Callback back to the instance

Each step can cost a frame. **Fixed in step 4 (commits 2 to 4).** Commit 2 took the hold-to-preview gesture off this path: it builds its ray from a camera snapshot and casts it at the globe on the instance thread. Commit 3 did the same for the click: the instance sends its ray to the simulation as one command, the simulation picks and applies the selection change, and the answer comes back as data the instance collects on its next frame. Commit 4 did the same for the box drag, which had its own trip of the same shape.

**e) Registry reads from instance threads (confirmed data race). Fixed.** `Application::Loop` submits `WM.update` to a worker, then calls `Instances.ReviseAndUpdate`, which runs every `GameInstance::Run` on its own thread at the same time. From there, `InteractionWheel::ShareInfoSelectedEntReceive` and `ReceiveBoxSelectResult` call `ECSHelper::IsValidEntity` and `TryGetComponent<OwnershipComponent>`, and `UnitSelection::PruneDestroyed` calls `IsValidEntity`, while the world thread is creating entities, adding components and destroying units. EnTT isn't thread-safe, so a click landing on the same tick as a spawn or death can read a half-updated pool. Fixed by step 4: picking and the ownership check move into the simulation, and the instance gets back a result (rule 5) instead of reading the registry itself. Commit 3 did this for the click and for the box's ownership check, so `InteractionWheel` no longer reads the registry. Commit 4 did the rest: the box is picked in the simulation too, and the simulation tells a player when a unit in their selection is destroyed, so `UnitSelection::PruneDestroyed` went. Nothing outside the world thread reads the registry now. Keep it that way: `IsValidEntity` and `TryGetComponent` are world-thread only.

**f) Commands carry things that only work inside one process.** `TryMoveEntityEvent` holds `Player*`. `TrySelectEntityEvent` held a `std::function` callback (gone in step 4 commit 3; the select commands carry a player id, a ray or entities, and a flag). Many render events hold raw Ogre pointers. None of these can be serialised (see section 5). The commands are fixed: step 6 commit 3.1 replaced the last `Player*` (in the move, preview and spawn commands, and in `OwnershipComponent`) with the player's id. The render events still hold Ogre pointers, but they never leave the process.

**g) The world thread touches Ogre directly. Fixed.** `ECSHelper::ChangeEntityVisibility` calls `EntityNode->setVisible()`, `ECSHelper::MoveEntityAlongSpherical` reads `getParentSceneNode()->getPosition()`, and the combat front-arc check in `WorldManager::EvaluateTickerComponents` calls `_getDerivedPosition()` (which can update Ogre's cached transforms). Like the old writes in (c), this is only safe because `RenderFrame` never overlaps `WM.update`, and nothing says so. The main thread's UI work does run alongside it. Fixed in step 2 (commits 1 and 2): positions live in `TransformComponent`, every per-unit render event names the unit by entity, and the render side looks its objects up in its own table, so the world thread never dereferences an Ogre pointer. The never-sent `ChangeEntityVisibility` was deleted.

**h) Render replies hold a raw pointer to the factory queue. Fixed.** Since (c) was fixed, `CreateSceneNodeEvent`, `CreateOgreEntityEvent` and `CreateFacingArrowEvent` carry `EventQueue* ReplyQueue` pointing at `ECSHelper::FactoryQueue`. If a `WorldManager` were ever torn down (leaving a match, starting a new one) with those events still on the render queue, the render thread would enqueue into freed memory. Today it can't happen: `Application` owns one `WorldManager` for the whole run, and `ECSHelper` never deletes its queue. Step 2 commit 3 removed the creation replies and their `ReplyQueue`. `RevalEntityRangeEvent` still carried the same kind of pointer for its answer until step 4 commit 1 moved the range check into the simulation and deleted it. A teardown must also clear `RenderSystem`'s per-unit table, since a new registry hands out the same entity values again.

**i) Scene node names are assumed unique. Fixed.** `RenderSystem::CreateSceneNodeFromEvent` hands back the existing node when the name is taken. When the reply arrives for a dead owner, `ECSHelper::ApplySceneNodeCreated` destroys the node unless some entity already holds it. If a live unit shares the name but hasn't had its own reply applied yet, the node is destroyed under it, and its reply then installs a dangling pointer. Names come from `Player::PreUnitPlace` (`UnitNode_<id>_<n>`), so a clash needs the counter to restart while old nodes exist, which means a new match with fresh `Player`s. Fixed in step 2 (commits 2 and 3): render objects are keyed by `entt::entity`, nothing is found by name, and a name already in use gets an unnamed node or mesh of its own instead of the existing one.

**j) Destroying entities mid-iteration. Fixed.** Two places removed units in a way that left dangling pointers:
- **Combat** called `Registry.destroy` on a killed defender inside the attacker loop, while holding references to the attacker's components and walking its `RangeCacheComponent` set. When the attacker's components were last in their pools (a newer unit killing an older one), swap-and-pop moved them into the dead unit's slots and the references pointed at freed storage. The same destroy also reshuffled the view, so an attacker could be visited twice. Kills are now collected and destroyed after the loop, and a unit with no health left neither attacks nor is attacked for the rest of the tick. Tests: `tests/WorldManagerCombatTests.cpp`.
- **The destroy button** (`ECSHelper::TryDestroyEntity`) destroyed the unit's render objects but left the entity in the registry, still pointing at them, so combat read freed Ogre objects the next tick. It now destroys the scene node and the entity, the same as a combat death. Tests: `tests/UnitRenderObjectTests.cpp`.

### 2.2 Rules from now on

1. **Queues only where data crosses a thread.** One inbox per thread (sim, render, each instance, app). Inside a thread, call functions directly.
2. **One action, one handler.** Building an entity, issuing an order and so on each happen in one function, never as a chain of events that depend on each other.
3. **Nothing points into ECS storage across a frame.** Refer to entities by `entt::entity` (check it with `valid()`), never by component address.
4. **The simulation never receives renderer types.** Commands use the simulation's own math types and entity IDs.
5. **Responses are data, not callbacks.** Instead of sending a `std::function` across a thread, the simulation publishes results (selection changes, order accepted or rejected) in the snapshot or a per-player result list.
6. **Events tell other parts what happened. Commands ask for something to be done.** Keep the two kinds of struct separate and named that way (`MoveOrderCommand` vs `UnitArrivedEvent`).

Possible later optimisation: replace `std::function<void(std::any)>` with a typed per-thread command buffer (`std::vector<std::variant<...>>`). This removes an allocation and an `any_cast` per event, and it's also the format that gets serialised for networking.

---

## 3. Frame structure

The current loop interleaves render, world and instances in a way that often lands a command a frame late, and `WM.update` receives a variable `DT` taken from the renderer. (Step 6 commit 1 replaced the variable `DT` with fixed ticks.)

Target:

```
every frame:
  1. Platform: pump SDL events → per-seat input state
  2. Seats: turn input into Commands (UI gets input first; whatever it doesn't consume goes to gameplay)
  3. Accumulator: while (accumulated >= TICK):
        sim.Step(commandsForThisTick)   // fixed timestep, e.g. 50 ms (20 Hz)
        publish Snapshot
  4. Render: interpolate between the last two snapshots by (accumulated / TICK)
  5. UI: update and draw each RmlUi context into its viewport
```

- A fixed tick is required for lockstep networking (section 5) and makes behaviour reproducible in tests.
- Interpolation keeps movement smooth even with a 10–20 Hz simulation.
- Picking moves to step 2. It needs the simulation's spatial data, not the renderer (section 4).

---

## 4. Rendering: separate first, then swap Ogre for bgfx

### 4.1 Separation (do this on Ogre first)

- **Components hold simulation data only:** position, orientation/forward, mesh *ID* (an enum or string handle), owner player ID. No `Ogre::*` types.
- **Math:** the simulation gets its own vector and quaternion types (a small header of your own, or `glm`). Don't use `Ogre::Vector3` in the simulation.
- **Render-side objects:** the renderer keeps `std::unordered_map<entt::entity, RenderObject>` and creates or destroys entries when the snapshot reports spawns and despawns (or via EnTT `on_construct` / `on_destroy` signals collected into a list).
- **Spatial index owned by the simulation:** you're on a sphere, so a hash of units by globe tile (or a simple bucketed grid in lat/long or tile ID) covers range queries (the REA range cache) *and* picking. Picking becomes: unproject the cursor → ray–sphere intersect → look up the tile bucket → nearest unit. No render-thread round trip. (Built in step 4 as a 3D hash grid rather than by tile: it needs no globe, so the simulation's tests and the time before the globe is built work the same.)
- **Indicators:** health bars and facing arrows are already moving to a per-frame snapshot (`SyncUnitIndicatorsEvent`). That's the right model. Extend it to everything.

Done when: no file in the simulation (WorldManager, ECSHelper, components, Pathfinder, Globe data) includes an Ogre header.

### 4.2 Swap to bgfx

What you build on bgfx yourself:
- Window/view setup: one bgfx *view* per split-screen viewport (`bgfx::setViewRect`), which maps directly onto the current `ViewPortController`
- Mesh loading (glTF via `cgltf` or `fastgltf`, both in vcpkg) → vertex and index buffers
- **Instanced drawing:** one draw call per mesh type with a per-instance transform buffer. This is the main performance win for high unit counts.
- Globe mesh: the existing GLSL globe shader needs porting to bgfx's `.sc` shader language
- Frustum culling per view (bounding spheres are enough)
- Debug text: `bgfx::dbgTextPrintf`, or Dear ImGui for tooling

Alternative considered: SDL3's GPU API (one fewer dependency, but younger tooling). Rejected: Ogre-Next (heavier, same coupling problem), raylib (too limited for split-screen at scale).

---

## 5. Online multiplayer readiness (deterministic lockstep)

An RTS with lots of units means a lot of game state but few player inputs, so the standard approach is lockstep: every peer runs the same simulation, and only **commands** go over the network.

| Blocker today | Where | Change |
|---|---|---|
| Variable timestep | `WM.update(DT)` uses the render delta | Fixed tick (section 3). Done in step 6 commit 1 |
| Commands aren't plain data | `Player*`, `std::function`, Ogre pointers in events | `struct Command { uint32 tick; uint8 playerId; uint16 seq; CommandType type; ... }` with entity IDs and simulation math only |
| Command order isn't fixed | Several instance threads enqueue into shared queues | Collect per tick, **sort by (tick, playerId, seq)**, then apply |
| Simulation depends on the renderer | Picking, scene nodes, Ogre math | Section 4.1 |
| Player identity = local slot | `InstanceNumber` used as the player ID | Separate **Seat** (local controller slot) from **PlayerId** (match participant) |
| Hash-order / float nondeterminism | `unordered_map` iteration (e.g. `CachedRangeEntities`), floats | Iterate in a fixed order in the simulation (sort by entity ID or use ordered containers). Same-binary floats on one platform are usually fine; consider fixed-point for cross-platform |
| Randomness | — | One seeded RNG owned by the simulation; nothing else may call it |

Once the simulation is a pure function `(state, commands for tick N) → state for N+1`:
- **Local split-screen is just several seats producing commands.** Online is the same thing with commands arriving from the network.
- Add input delay (about 2–4 ticks / 100–200 ms) so remote commands arrive in time. Rollback is not needed for an RTS.
- **Desync detection from day one:** hash the relevant simulation state every N ticks and compare between peers.
- Transport: GameNetworkingSockets (reliable UDP, plus Steam relay for NAT traversal if shipping on Steam) or ENet.
- Bonus: replays become "initial seed + command log" for free.

---

## 6. Local multiplayer: controllers

The real problem is persistence across reconnects, not identifying devices while they're connected:
- SDL instance IDs (`which`) are already unique per connection, and `InputListener` keys on them correctly.
- Identical pads share a GUID. A serial (`SDL_GetGamepadSerial`) is only available on some hardware (usually PlayStation / Switch Pro; not Xbox over XInput).

Use the console model instead of device identity:
- **Players own seats, not devices.** A "press A to join" lobby binds a device to a seat.
- On disconnect, the seat is parked (that player is paused or marked "controller disconnected"). The next *unclaimed* pad that presses a button is offered that seat.
- Use the serial, where present, only as a hint for automatic reclaiming.
- `SDL_SetGamepadPlayerIndex` lights the matching LED on pads that have one.

Moving to SDL3:
- Use the **Gamepad** API and its events (`SDL_EVENT_GAMEPAD_BUTTON_DOWN`, `SDL_GAMEPAD_BUTTON_SOUTH`, …) instead of raw joystick events. This removes most of the manual `ControllerBindings` index resolution in `InputDevice.h` / `InputListener`.
- `SDL_EVENT_GAMEPAD_ADDED` / `_REMOVED` replace polling `SDL_NumJoysticks()`.
- KBM stays a single seat. SDL3 does support multiple mice and keyboards on some platforms, but that's not worth chasing.

---

## 7. UI: RmlUi

- An HTML/CSS-like layout and styling engine (`.rml` / `.rcss` files), with data binding and keyboard/gamepad navigation.
- **One `Rml::Context` per seat/viewport**, so each split-screen player has their own focus and navigation. This is what replaces the hand-built `GenericButton` / `GenericSlider` / `OverlayController` / `InteractionWheel` drawing.
- Input routing: feed each seat's input to its context first. If RmlUi consumes it, gameplay doesn't see it.
- UI reads the simulation snapshot (selection, health, resources) through data models. Button presses produce **commands**, like any other input.
- Dear ImGui stays for debug and dev tools only.
- Requires: the bgfx `RenderInterface` (section 1) and fonts (FreeType, the default port feature; the existing `resources/font` can be reused).

---

## 8. Order of work

Each step leaves the game runnable. Tests (doctest) should grow alongside, especially for the simulation once it stops depending on the renderer, since it then becomes straightforward to test.

1. ~~**Fix the reference_wrapper / ECS storage hazard** (2.1c). Small, and it removes a real bug.~~ Done. The reply events it added are temporary: step 2 removes Ogre pointers from components, and with them the need to send anything back.
2. ~~**Simulation math and components without Ogre**, plus render-side objects keyed by `entt::entity` (4.1).~~ Done. Still on Ogre. Also fixes 2.1g (world thread touching Ogre), 2.1h (reply queue pointer) and 2.1i (node name clashes).
   Split into these commits, each leaving the game runnable and the tests passing:
   1. ~~**Unit positions in a `TransformComponent`.**~~ Done. The simulation had no position of its own: it lived in the scene node, and movement read it back from Ogre every tick. Now `SimMath.h` has the simulation's own `Vec3` (no Ogre), and `TransformComponent { Position, Up }` is added on spawn from the spawn event, so a unit has a position from its first tick. Movement, the path preview start point, the combat front-arc check (no more `_getDerivedPosition()`), facing towards an attacker, the facing order, the move/preview start tile and the health bar's anchor position all read it. `FacingComponent::Forward`, `ComputeSurfaceFacing` and `IsTargetWithinFrontArc` (moved to `TraversalComponents.h`) use `Vec3`. `OgreConversions.h` (`ToOgre` / `ToSim`) is the only bridge, used where data still crosses to the renderer. The dead `MoveEntityAlongSpherical` (hard-coded globe centre, never sent) and the `ATTACK_LOGIC_EARLY` error went. Combat is now testable without scene nodes: `tests/WorldManagerCombatTests.cpp` checks that a defender behind the attacker takes no damage, and `tests/SimMathTests.cpp` checks `Vec3` against Ogre.
   2. ~~**Address per-unit render objects by entity.**~~ Done. `RenderSystem` keeps `std::unordered_map<entt::entity, UnitRenderObjects>` (scene node, mesh entity, arrow node and object), filled when they're created. Every per-unit render event (`SetEntPositionEvent`, `RotateEntToSurfaceNormalEvent`, `ChangeEntMaterialEvent`, `AddOwnerShipToEntEvent`, the facing arrow's orientation and visibility events, `DestroyNodeEvent`, `RevalEntityRangeEvent`, `NotifyConsequentialEntityStateChange`) names the unit by `entt::entity` instead of an Ogre pointer. The range check answers with entities, not scene nodes. The health bar snapshot carries position, up and entity, and the render side adds the mesh height. After this the world thread never dereferences an Ogre pointer (2.1g done), though components still hold them. Because a unit's destroy event now always follows its creation requests on the same queue, the render side destroys objects for a unit that died mid-creation itself, and the world side no longer hands orphaned nodes back. The unused `CachedRangeEntities` map went too. Tests: `tests/UnitRenderObjectTests.cpp`, `tests/FacingArrowTests.cpp`.
   3. ~~**Drop render pointers from components.**~~ Done. With nothing on the world side reading them, `OgreComponent` / `MeshComponent` / `FacingArrowComponent` become simulation data (mesh name, whether the arrow is shown). The reply events, `ECSHelper::Apply*`, the `ReplyQueue` pointer (2.1h) and `FindEntityFromSceneNode` / `FindEntityFromOgreEntity` go. Node names are no longer used to find anything (2.1i). The creation steps that retried until a render reply arrived now finish in one pass. The event chain itself stays until step 3. In the end `OgreComponent` went entirely (nothing on the world side needed it), `MeshComponent` keeps just the mesh name, and `FacingArrowComponent` just `Shown`. `RenderReplyTests.cpp` became `UnitRenderObjectTests.cpp`.
   4. ~~**Commands and spawn events carry simulation math.**~~ Done. `TryMoveEntityEvent`, `TryFaceEntityEvent`, `RequestPathPreviewEvent` and the `Create*Event` spawn events use `Vec3` (rule 4), so `ECSFactoryEvent.h` and `WorldEvent.h` stop including Ogre. Conversion happens where input is turned into a command (`InteractionWheel`). The factory events that only carry spawn data (`RequestSceneNodeEvent`, `AddTransformComponentEvent`, `AddFacingComponentEvent`, `OrientateEntityEvent`) use `Vec3` too. `ECSHelper` still converts when it sends to the render side or asks `GlobeInterface` for a tile; commits 5 and 6 remove those.
   5. ~~**Globe data and Pathfinder without Ogre.**~~ Done. `Globe` and `Tile` store `Vec3`, `CastRay` takes the simulation's own ray type, and building the visual `Ogre::Mesh` moves out of `Globe` into `GlobeInterface` (the render side). `Pathfinder` then has no Ogre types. The ray type is `SimRay`, and `IntersectRaySphere` copies Ogre's ray-sphere test exactly. `Vec3`'s divide and normalise now multiply by the inverse, as Ogre does. A temporary fingerprint test confirmed the port: tile data, mesh buffers, ray casts and tile lookups were bit-identical before and after, so a seed still generates the same world. `tests/SimMathTests.cpp` keeps parity tests for the ray test and the rounding.
   6. ~~**Render events the simulation sends carry simulation math.**~~ Done. Added when commit 6 below turned out to need it: the events the simulation sends (unit render objects, position, orientation, facing arrow, health bar snapshot, range query, path preview) were in `RenderEvent.h` with Ogre vectors, so the simulation could not send them without including Ogre. They moved to the Ogre-free `UnitRenderEvent.h` and carry `Vec3`; `RenderSystem` and `UnitIndicatorController` convert as they read them. `RenderQueryFlags` became plain `uint32_t`. `RenderEvent.h` keeps only what the render side and UI send, and includes the new header so its includers still compile.
   7. ~~**The simulation reaches the renderer only through a queue it's given.**~~ Done. `WorldManager` and `ECSHelper` stop calling `RenderSystem::GetInstance()` and including `RenderSystem.h`. They're handed the render `EventQueue*` and a `const Globe*`, which also makes them constructible in tests without Ogre. Ends with the step's done-when check: no simulation file includes an Ogre header.
      What it became: `SimulationLinks` (`SimulationLinks.h`) holds the render `EventQueue*` and a `GlobeSource` function rather than a plain `const Globe*`, because the globe is built on a worker after `WorldManager` exists and is only published once complete. `RenderSystem::LinksForSimulation()` supplies both, and `Application` passes them to `WorldManager`, which shares them with its `ECSHelper`. With no globe, path steps and movement do nothing and a move order fails tile resolution, where before they would have dereferenced null. Tile positions, normals and lookups come straight from `Globe`; `GlobeInterface::GetWorldPositionForTile` / `GetWorldNormalForTile` lost their last callers and were removed. Simulation tests that need no renderer use `tests/DetachedRenderQueue.h` (a queue nobody reads, no globe). `tests/SimulationGlobeTests.cpp` covers both sides of the globe link: with no globe a move order starts no search, a preview starts none and a unit holding a path stays put; with a real `Globe` handed over through `GlobeSource`, a move order walks the unit to exactly the goal tile's surface position and normal, and a preview sends the route from the unit to that tile. The check passed: following every `#include` from `WorldManager.cpp`, `ECSHelper.cpp`, `Pathfinder.cpp`, `Globe.cpp` and `EntityConstructionTemplates.h` reaches 35 files and no Ogre header.
      Found along the way, not fixed: the render side applies the globe's centre twice. `Globe`'s vertex positions already include `Center`, and `GlobeInterface` also moves the globe's scene node to `Center`; the ray cast and `FindTileAtWorldPosition` undo the node offset, so input agrees with the drawn globe, but the simulation now uses `Globe`'s own frame. `Center` is always zero today, so nothing is off; if it ever isn't, drop the node translation in `GlobeInterface::FinaliseGeneration`, the node offset in `CastRayFromWorld`, and the matching offset in `CastWorldRayAtGlobe` (`CursorRay.h`, added in step 4 commit 2). `FindTileAtWorldPosition`, the other lookup, was removed in step 4 commit 2.

3. ~~**Single-step entity construction**, deleting the creation event chain and its retries (2.1b).~~ Done. The retries had already gone in step 2 commit 3, so this removed the chain itself. The instance sends one `SpawnUnitCommand` or `SpawnCityCommand` (`WorldEvent.h`, rule 6 naming), replacing `CreateAttackingEntityEvent` and `CreateUnitProducingGameObjectEvent`. `ECSHelper::SpawnUnit` / `SpawnCity` handle it by calling `EntityTemplates::BuildUnit` / `BuildCity`, which create the entity, add every component and queue its render requests in one call (scene node, mesh, owner tint, orientation, then the facing arrow), and return the entity rather than a `shared_ptr<entt::entity>`. Code already on the world thread, tests included, calls `SpawnUnit` / `SpawnCity` directly. Removed: the 14 `Add*` / `Create*` / `Request*` / `Orientate*` factory events and their handlers, `CreateBasicWorldEntityEvent` / `CreateMeshWorldEntityEvent` / `CreateGameObjectEvent` (only `ECSTests` sent the first two, and an entity with no position or owner isn't anything the game makes), and `ECS_WRONG_CREATION_ORDER`, which can no longer happen. Behaviour changes: no tick sees a partly built entity, and a new unit's range check is queued in the same pass instead of the next one. A city no longer asks for a range check, which did nothing since it has no range cache. Tests: `tests/EntitySpawnTests.cpp` (was `ECSHelperComponentEventTests.cpp`) checks that one dispatch builds a whole unit or city from its command, the order of the render requests, that a destroy in the same pass queues behind them, and the same-pass range check. `ECSTests`' two Ogre-backed creation tests went with the events they sent.
4. ~~**Simulation-owned spatial index and picking.**~~ Done. Removes the render-thread round trip (2.1d) and the registry reads from instance threads (2.1e).
   Split into these commits:
   1. ~~**Range checks in the simulation.**~~ Done. `SpatialIndex` (`SpatialIndex.h`) is a hash grid of positions with a radius query whose answer comes back in entity order. `WorldManager::RefreshUnitRanges` refills it every tick, after the factory queue (so a unit placed this tick can fight in it) and before combat, and rewrites every unit's `RangeCacheComponent` with the enemy units within its range. It used to be an Ogre sphere query on the render thread, asked when a unit spawned or moved and answered a frame or more later. Removed: `RevalEntityRangeEvent` (the last event carrying a reply-queue pointer, 2.1h), `EntitiesInRangeUpdateEvent`, `NotifyConsequentialEntityStateChange`, `ECSHelper::IssueRangeRevalEvent` / `UpdateAndColludeEntityRanges`, `RenderSystem::EntityRangeCheck`, and the `RANGE_CHECK_TOO_EARLY` / `RANGE_CHECK_FAILED` errors (the first was already unused). Behaviour changes: a unit standing still now notices an enemy walking into range on the next tick (it used to wait until that enemy's next move, since only the mover and the units already in its cache were rechecked); a new unit can fight in the tick that builds it; and range is measured between unit positions rather than from one unit's position to the edge of the other's bounding box, which for a 0.025 × 0.1 unit mesh at an angle on the globe reached a little further in some directions than others. Cities still aren't targets. Tests: `tests/SpatialIndexTests.cpp`, `tests/UnitRangeTests.cpp`, and `tests/WorldManagerCombatTests.cpp` now checks the range caches the simulation filled instead of filling them by hand.
   2. ~~**Cursor rays built by the instance.**~~ Done. Added when commit 3 below turned out to need it: the instance can only send its cursor's ray if it can build one, and the camera is an Ogre object owned by the render thread. `CameraSnapshot` (`CursorRay.h`, no Ogre) holds a camera's inverse view-projection matrix, and `RayThrough` turns a point on the viewport into a `SimRay` with the same arithmetic as `Ogre::Camera::getCameraToViewportRay`. `RenderSystem::PublishCameraSnapshots` takes one for every claimed viewport at the end of `RenderFrame`, and `TryGetCameraSnapshot` hands an instance its own under a lock. `CastWorldRayAtGlobe` casts such a ray at `Globe`, undoing the drawn globe's extra `Center` offset (see commit 7 of step 2) the way `GlobeInterface::CastRayFromWorld` does. The hold-to-preview gesture now finds the ground under the cursor on the instance thread every frame, where it used to send a full pick through the render queue and wait for it to come back. The click still asks the render side which unit its ray hits, but `StartRayTraceEvent` carries the ray rather than a screen point and an `InputDevice*`. `NotifyRayResult` carries the hit tile, so the preview no longer calls `GlobeInterface::FindTileAtWorldPosition`, which read the globe's scene node from the instance thread; it had no other callers and went, along with `ViewPortController::GetWorldRayForDevice`. Behaviour changes: the preview never picks a unit. It used to handle its answer like a click, so sweeping the cursor over one of your own units mid-preview replaced the selection with that unit (and the move then committed for it), and sweeping over somebody else's turned the selection to face it. A cursor ray now goes through the camera as it was last drawn, rather than as it was when the render thread got round to the request. Tests: `tests/CursorRayTests.cpp` checks the snapshot's rays against the Ogre camera's to the bit, that each device gets its own viewport's camera and an unclaimed one gets none, that a snapshot stays as drawn until the next is published, and the globe cast with the globe at and away from the origin.
   3. ~~**Click picking in the simulation.**~~ Done. The instance sends `SelectAtCursorCommand { PlayerId, SimRay, Additive }` (`WorldEvent.h`) straight to the factory queue. `ECSHelper::SelectAtCursor` casts the ray at the globe (`CastWorldRayAtGlobe`), then at every selectable entity's pick shape no further away than the ground (`UnitPicking.h`), and applies the click itself: one of the player's own becomes the selection, joins it with Additive, or leaves it with Additive if it was already in it; open ground or somebody else's unit turns the player's selected units to face where the ray met the ground. The pick shape is `SelectableComponent`, an upright cylinder as wide and tall as `unit.mesh` / `city.mesh`, added by `BuildUnit` / `BuildCity`.
      The selection moved into the simulation with it, because removing the `TrySelectEntityEvent` callback (rule 5) left the box no way to get its answer back either. `SelectedComponent` is now the selection, not a copy of it, and carries an `Order` so a player's selection is reported longest-selected first (the path preview's lead unit). The box result went to the simulation as `SelectUnitsCommand` (still picked on the render side until commit 4 replaced it with `SelectInBoxCommand`) and BACK as `ClearSelectionCommand`. After each of the three, the simulation posts the player a `SelectionResult` (their whole selection, plus where a click on open ground landed, for the wheel to build on) to a per-player mailbox on `ECSHelper`, which the instance empties each frame with `TakeSelectionResults`, under a lock. No pointer to the instance travels with the command. `UnitSelection` became a mirror that `ReplaceWith` overwrites.
      Not the spatial index, as first planned: it holds only units that can fight, refilling one with cities as well every tick would cost more than walking every selectable once per click, and a ray at a low angle can meet a unit a long way from where it meets the ground, so "units near the hit" could miss the one in front.
      Removed: `StartRayTraceEvent`, `RayPickResult`, `RenderSystem::AssembleRayTraceEvent`, `RefineHit` and the ray scene query; `NotifyEntityResult`, `SelectEntitySuccessEvent`, `TrySelectEntityEvent`, `TryUnselectEntityEvent` and `TryFaceEntityEvent` (the face order is part of the click now); `InteractionWheel::ShareInfoSelectedEntReceive`, which read the registry from the instance thread to see whose unit was clicked; `UnitSelection::Request` / `Confirm` / `Remove` / `Clear`.
      Behaviour changes: a click is answered on the instance's next frame after the simulation's next tick, rather than after a render frame and two more queue hops. Clicks hit an upright cylinder rather than the mesh's bounding box, so a pick no longer depends on which way the mesh is turned; the box's corners, out to 0.0177 from a unit's axis rather than 0.0125, no longer count. A box drag's units are ordered by entity rather than by the order their approvals came back. A preview result that arrives after the gesture has ended is dropped; it used to be taken as a click on the ground and turn the selection.
      Tests: `tests/UnitPickingTests.cpp` (the cylinder test, and choosing the nearest entity in front of the ground), `tests/ClickSelectionTests.cpp` (each click outcome and its result against a real globe, a unit behind the globe, per-player results, no globe, box and BACK). `UnitSelectionTests`, `SelectionClearTests` and `UnitIndicatorPolicyTests` now go through the commands; the click-to-face tests moved from `FacingOrderTests` into `ClickSelectionTests`. `tests/TestGlobe.h` shares one generated globe between test files.
   4. ~~**Box selection from the simulation, and deaths in the selection.**~~ Done. A finished box drag sends `SelectInBoxCommand { PlayerId, CameraSnapshot, the rectangle's corners, Additive }` (`WorldEvent.h`) straight to the factory queue, as the click does. `CameraSnapshot::BoxVolume` (`CursorRay.h`) turns the rectangle into four side planes and the near plane, built the way Ogre's `getCameraToViewportBoxVolume` builds them; `SimPlane` (`SimMath.h`) is the plane type. `ECSHelper::SelectInBox` takes every selectable entity whose pick cylinder touches the volume (`UprightCylinderTouchesVolume` and `SelectablesInBox`, `UnitPicking.h`), in entity order, leaving out those over the globe's horizon from the snapshot's new `Position`. The player's own among them join the selection, as `SelectUnitsCommand` did. The horizon test moved into `SimMath.h` as `IsBeyondHorizon`, which `GlobeInterface::IsPointBeyondHorizon` now calls.
      Deaths: `ECSHelper::DestroyEntity` is now the one way an entity leaves the simulation, for a combat death (`WorldManager::EvaluateTickerComponents`) as well as an ordered destroy (`TryDestroyEntityEvent`). If the entity was selected, its player is posted a `SelectionResult` without it, which the instance mirrors like any other.
      Removed: `StartBoxSelectEvent` and `BoxPickResult` (with them `RayTraceEvent.h`, now empty), `NotifyBoxSelectResult`, `SelectUnitsCommand`, `RenderSystem::AssembleBoxSelectEvent` and its plane-bounded volume query, `PlayerGeneralControl::OnCompletedBoxSelect`, `InteractionWheel::ReceiveBoxSelectResult`, and `UnitSelection::PruneDestroyed` along with `UnitSelection`'s `ECSHelper*`. `ViewPortController::GetWorldVolumeForRect` stays for the test that checks `BoxVolume` against it. `RenderQueryFlags::kSelectableUnit` is still put on unit meshes, but no query reads it any more.
      Behaviour changes: a box is answered on the instance's next frame after the simulation's next tick, rather than after a render frame and three more queue hops. A box tests the same upright cylinder as a click instead of the mesh's bounding box, so it no longer depends on which way the mesh is turned. The horizon is measured from the camera as it was last drawn. A box drag before this player's viewport has published a camera is dropped; it used to come back empty, and without the add modifier that emptied the selection. A unit killed while selected leaves the player's selection on their next frame after the tick that killed it, rather than the next time the wheel happened to check.
      Tests: `tests/UnitPickingTests.cpp` (a cylinder against each kind of plane, and the box's entity order whatever order the registry stores them in), `tests/ClickSelectionTests.cpp` (the box's own-units filter, what is inside a rectangle, corners in any order, replace and add, an empty box, a unit the edge passes through, a unit behind the globe, and deaths: the selection without it, only the player who had it hears, nothing for an unselected death), `tests/WorldManagerCombatTests.cpp` (a combat death reported to the player who had the unit selected), `tests/CursorRayTests.cpp` (the snapshot's camera position, and `BoxVolume`'s planes against Ogre's camera). `SelectionClearTests` and `UnitIndicatorPolicyTests` select by click now, and `SelectionClearTests` checks a death reaching the wheel. `tests/TestCamera.h` builds a camera snapshot without a renderer.
5. ~~**Queue consolidation:** one inbox per thread. Remove same-thread buses (2.2).~~ Done.
   Split into these commits, one thread at a time:
   1. ~~**The world thread's one inbox.**~~ Done. `ECSHelper::FactoryQueue` is renamed `CommandQueue` and is the simulation's only inbox: every command from another thread goes there, and `WorldManager::Tick` dispatches it first. Removed: `WorldManager::WorldQueue` / `WorldBus`, which nothing sent to or subscribed on, and `EntityInteractionEvaluator::InteractionQueue` / `InteractionBus`, which only the tests used; combat already called `ProcessAttackEvent` directly, and the tests now do too. `ECSReporter`'s queue stays for now: `ErrorReporter` is the same on every thread and gets its own commit. No behaviour change.
   2. ~~**The instance thread's one inbox.**~~ Done. `GameInstance::LocalQueue` is the only queue an instance reads: `InputListener` sends a device's raw input and reconnect prompts there (the overseer registers it once the instance exists), the main thread its resizes and config reloads, and the render thread the wheel's button presses. `GameInstance::Run` dispatches it first, after `InputTranslator::BeginFrame` clears the per-frame motion and scroll, and before `InputTranslator::Update` (the stick and shoulder integration that used to follow the dispatch inside it). The classes that handle it subscribe on the instance's bus: `InputTranslator::Listen` and `InteractionWheel::Listen`, which also keeps the inbox to register its button callbacks with. Same-thread hops became calls. The translator's actions are an `InstanceAction` list (`ActionCommand.h`, a `std::variant` of the context, back and drag-select commands) that `GameInstance` takes with `TakeActions` and hands out in `HandleAction`. `PlayerGeneralControl::Update` returns a `ControlFrame` (orbit, cursor moved, zoom) that `GameInstance::ApplyControlFrame` acts on, and calls the wheel's `PreviewGround` / `CommitPathPreview` itself. `Player::PlayerQueue` became a per-player result (rule 5): the world thread adds to `ECSHelper::PostUnitProgress`, and the instance takes the total each frame with `TakeUnitProgress` and gives it to `Player::AddUnitProgress`, so production no longer goes through `OwnershipComponent::GamePlayer`.
      Removed: `InputTranslator`'s `InputEvents` / `WaitingEvents` and `ActionBus` / `ActionQueue`, `PlayerGeneralControl::TriggerBus` / `TriggerQueue` and `PlayerControlEvent.h`, `InteractionWheel::ForeignNotifBus` / `ForeignNotifQueue`, `NotifyRayResult` (`ShareInfoEvent.h`; the wheel takes the `GlobeRayHit`), `CommitPathPreviewEvent`, `Player`'s bus and queue and `PlayerEvent.h`, `Cursor`'s bus with `CursorEvent.h` (nothing ever sent `ChangeCursorVisibilityEvent`; `Cursor::ChangeVisibility` takes a bool), the never-subscribed `InteractionWheel::OnPressActionCommand`, and the instance-side copies of `UseActionCommand` and `PressActionCommand`, which nothing on the instance listened for (the render thread still gets the press). `UpdateAndWarmupContext` is now `InteractionWheel::TakeSelectionResults`.
      Behaviour changes: the preview's ground and the release that commits it reach the wheel in the frame they're found, rather than at the wheel's next update (the next frame, unless the cursor had moved). Resizes, config reloads, button presses and unit progress are handled at the start of the frame rather than part-way through or at the end. Actions the translator produces in `Update` (a pad's stick moving the select gesture) are handled the same frame rather than the next. The wheel takes the simulation's selection results once a frame, where it also took them a second time on frames the cursor moved. Unit progress that arrives between two frames is summed before it's added, so its float rounding can differ in the last place.
      Tests: `InputListenerTests` deliver raw input through an inbox the translator `Listen`s on, `SelectionClearTests` call `PreviewGround` / `CommitPathPreview`, `PlayerTests` call `AddUnitProgress`, and `WorldManagerCombatTests` takes the production through `TakeUnitProgress`, with a new case checking it waits per player, sums across ticks and is handed out once.
   3. ~~**The main thread's one inbox.**~~ Done. `Application::AppQueue` is the only queue the main thread reads, and `Application::Loop` dispatches it first. `InstanceOverseer` is handed the app's bus and inbox: it subscribes its two camera handlers (`MoveViewport2DOrbit`, `ChangeOrbitDepth`) on `Appbus`, and gives every `GameInstance` `AppQueue` as its upstream queue, so an instance's orbit and zoom requests arrive there. Same-thread hops became calls: `ReviseAndUpdate` calls `RegisterNewInstance(InputDevice*)` for each new device after the frame's instances have run (as the old dispatch at its end did), then `RecalculateViewPortSizes()` once if any were added; `Application::BroadcastConfigChange` calls the now public `InstanceOverseer::ForwardConfigChange`.
      Removed: `InstanceOverseer::InstanceQueue` / `InstanceBus`, `RegisterInstanceEvent` and `RecheckViewPortSizeCommand` (`InstanceEvent.h`), `InputAnalyser::MetricBus` / `MetricQueue` (nothing sent to it), and `PlayerUI::PlayerUIBus` / `PlayerUIQueue` (built without a bus, so it could never deliver anything).
      Behaviour changes: an instance's camera requests are handled at the start of the next frame, rather than at the end of `ReviseAndUpdate`; both are before the next `RenderFrame`, so the camera moves on the same drawn frame. When a device is plugged in, every instance is sent its new viewport size in the same frame, where it used to be the next. A config reload reaches the instances' inboxes before they run that frame, rather than after.
      Tests: none added. The overseer builds viewports through the `RenderSystem` singleton, so it can't be built in a test without a renderer; the existing 305 cases pass.
   4. ~~**Error reporting.**~~ Done. Each `ErrorReporter` held its own bus and queue, mostly drained on the thread that filled it, so an error showed up whenever its owner next called `Dispatch`. Now `ErrorReporter::Report` (was `EnqueueError`) writes the error straight away on the reporting thread, under one lock shared by every reporter so lines from different threads don't cut into each other. A derived error is logged as the `Error` it holds. The reporter has no state left; it stays a class for now so the constructors that take one don't all change in this commit.
      The one handled error was `DeadDeviceIdError`, whose handler (`InputListener::RemapOrCreateDevice`) the reporter called at the start of the next `InputListener::Update`. `InputListener::ReportAndRemap` now logs it and calls `RemapOrCreateDevice` itself, in the same function (rule 1).
      Removed: `ErrorReporter::AddHandler`, `Dispatch` and its bus and queue; every reporter's `Dispatch` call; `OverlayController::ParentUpdate` and `RenderSystem::UpdateExclusiveHandlers`, which did nothing else; and `InputAnalyser::MetricError`, which never reported anything. `OverlayEvent.h` and `OverlayInfo.h` include `EventQueue.h` themselves, rather than getting it through `ErrorReporter.h`.
      Behaviour changes: errors appear in the log when they happen, in the order they happen, rather than when their reporter was next dispatched. The keyboard and mouse device is made while `InputListener` is built, and a controller with an unknown id gets its device in the same `Update` that sees it, rather than one `Update` later. Errors reported where nothing ever dispatched (the reporters tests hand to `ConfigManager`) are now printed.
      Tests: `tests/ErrorReporterTests.cpp` checks an error is logged without a dispatch, a derived error is logged as its base, and that reports from eight threads at once stay one line each. `ErrorReporterExtraTests.cpp` went with the handlers it tested. `tests/InputListenerTests.cpp` checks the keyboard and mouse exist once the listener is built.
      Found along the way, not fixed: `InputListener::Update` runs on a pool thread while `InstanceOverseer::ReviseAndUpdate` runs on the main thread, and the overseer calls `GetUnintegratedDevices` (reads `Devices` and `ListeningQueues`) and `AddListenerQueue` (writes `ListeningQueues`) while `Update` can add to `Devices` and read `ListeningQueues`. This was already the case before this commit, since the old handler also ran inside `Update`. The seat model (step 7) is the natural place to fix it.
6. **Fixed tick + interpolation**, and commands as plain data with deterministic ordering (3, 5).
   Split into commits:
   1. ~~**A fixed tick.**~~ Done. The simulation used to be stepped once a frame by the render frame's length (`WM.update(RenderSystem::GetDeltaTime())`), so how far a unit walked in a step and how much damage landed in one depended on the frame rate. Now every tick is `kSimTickSeconds` (0.05 s, 20 Hz) long. `SimClock` (`SimClock.h`) turns each frame's length into a whole number of ticks, keeping whatever is left over (less than a tick) for the next frame. A frame that would need more than `kMaxSimTicksPerFrame` (5) runs that many and drops the rest, so a hitch or the globe build doesn't come back as a burst of ticks that makes the next frame longer still; a negative or non-finite frame time adds nothing. `Application::Loop` advances the clock on the main thread and, when ticks are due, submits one pool task that runs that many `WorldManager::Step()`s; on most frames at a high frame rate it submits none. `WorldManager::update(float)` became `Step()`, which runs one tick and reports anything it throws, as `update` did.
      Behaviour changes: a command (a move, a click, a spawn) is picked up by the next tick, up to 50 ms after it was sent, rather than within the frame. Units now move in 20 Hz steps on screen, since the render side is only told positions when a tick runs; commit 2 interpolates between ticks (done). Combat, production, movement and the combat indicator's timer advance by the same amount per tick at any frame rate.
      Tests: `tests/SimClockTests.cpp` (one tick per tick-long frame, short frames adding up, a long frame keeping its remainder, the cap dropping the backlog, bad frame times, and the same number of ticks a second however it's cut into frames). The tests that drove the simulation with `update(DT)` call `Step()` instead. Their setup tick used to pass no time, and now it is a real tick that also swings, so the combat tests check one swing of `Damage * kSimTickSeconds` in that tick (the front-arc test turns its attacker before the tick rather than after), the lethal ones give their attackers enough damage to kill in one tick, and production is checked per tick.
   2. ~~**Interpolation.**~~ Done. The render side draws each unit between where it stood at the end of the last two ticks, by how far the clock is into the next tick (`SimClock::Alpha`). Each unit's `UnitRenderObjects` holds a `TickPositions` (`TickInterpolation.h`, no Ogre): `SetEntPositionEvent` now only records where the tick under way put the unit, and the new `SimTickEndedEvent`, which `WorldManager::Step` sends after every tick (one that threw included), moves every unit's positions on by a tick. A unit the tick said nothing about therefore settles where it is rather than being drawn part way along a step it has finished. `RenderFrame(float TickAlpha)` calls `PlaceUnitsBetweenTicks` after draining the render queue, which sets every node's position and pins the health bars to where their units are drawn (`PinUnitIndicators`); `SyncUnitIndicators` only keeps the tick's snapshot now. The facing arrow hangs off the node, so it follows for free.
      Behaviour changes: units walk smoothly again, drawn one tick (50 ms) behind the simulation, which is the price of only drawing positions it really reached. Health bars follow the drawn unit instead of jumping to each tick's position. Turning to a new tile's surface normal and the facing arrow's direction still change on the tick, not between; the path preview's first point is the unit's tick position.
      Tests: `tests/TickInterpolationTests.cpp` (`TickPositions`: a new unit standing still, a move showing only once its tick has ended, settling after a tick with no move, the last move in a tick winning, alpha clamped; `SimClock::Alpha`; and that each `Step` ends with `SimTickEndedEvent` behind the tick's own events). `tests/UnitRenderObjectTests.cpp` checks a node drawn between two ticks against the real render side, and a new unit drawn where it was made; its position test ends the tick and places the units before checking the node.
   3. **Commands as plain data, in a fixed order.** Collect each tick's commands, sort them by (tick, player, sequence), and drop the in-process pointers they still carry (`Player*` in the move and spawn commands).
      Split into these commits:
      1. ~~**Commands name the player by id.**~~ Done. The move, preview and spawn commands carried the issuing `Player*`, and `OwnershipComponent` kept the owner's `Player*` beside its id; the move and preview handlers compared the two pointers to decide whether the player owned the unit. A pointer means nothing in another process, so each command now carries `PlayerId` only, `OwnershipComponent` is just `PlayerID`, and ownership is checked by id, the way the destroy and select commands already did. Nothing read `OwnershipComponent::GamePlayer` any more (unit progress went through `ECSHelper::PostUnitProgress` since step 5 commit 2), so it went. The three commands still named as events took rule 6 names: `TryMoveEntityEvent` became `MoveUnitCommand`, `RequestPathPreviewEvent` became `PreviewPathCommand` and `TryDestroyEntityEvent` became `DestroyEntityCommand`, and their handlers are `ECSHelper::MoveUnit` / `PreviewPath` (was `ValidateEntityMovement` / `RequestPathPreview`). `WorldEvent.h`, `ECSFactoryEvent.h` and `CommonGameObjectComponents.h` no longer include `Player.h`. No behaviour change: an instance's player id and its `Player` were always the same player.
         Tests: the tests that made a `Player` only to point a command at it don't any more. `tests/SimulationGlobeTests.cpp` checks that a move or a preview from a player who doesn't own the unit starts no search and leaves the unit where it is.
      2. **The simulation's inbox holds commands as data.** Every command the simulation accepts is one alternative of a `std::variant`, and its inbox is a list of them rather than an `EventQueue` of `std::function`s published on an `EventBus`. Applying one is a `std::visit` into the handler, with no `std::any` in between. This is also the form a command takes on the wire (section 5).
      3. **Each tick's commands in a fixed order.** Every command is stamped with its player and that player's sequence number as it's queued, and the tick that takes them applies them sorted by (tick, player, sequence), so two players' commands landing in the same tick are applied in the same order whichever thread queued first.
7. **Seat model + SDL3** (6).
8. **bgfx renderer** replacing Ogre (4.2). Contained, because of step 2.
9. **RmlUi** (7). Could come before 8 if the UI work is more urgent, but then you'd write its Ogre render interface only to throw it away.
10. **Networking:** lockstep on top of the step-6 command stream, plus desync hashing (5).

Steps 2–6 are the real architectural work. Everything after them gets much easier once they're done.
