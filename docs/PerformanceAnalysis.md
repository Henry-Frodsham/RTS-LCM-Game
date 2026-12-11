# Performance analysis: CPU, GPU and input latency

December 2026, at commit `c4b06fe` (branch `globe_and_movement_redesign`). This report measures each part of the game in turn: building the globe, pathfinding, simulation ticks, selection, the render frame, the GPU, and input latency. It then ranks the bottlenecks it found. Profiling.md covers how to use the tools. This file records what they showed.

## Summary

| # | Bottleneck | Kind | Severity |
|---|---|---|---|
| 1 | The main thread waits for simulation ticks every frame, so a slow tick stalls rendering and input | CPU, latency | **Fixed** (see below). Was: 2500 marching units gave 64 ms ticks and **~320 ms frames (3 fps)** |
| 2 | `RefreshUnitRanges` is O(N²·log N) for a dense army: every range query returns almost every unit and then sorts them | CPU (sim) | **Fixed** (see below). Was: 83–93% of tick time; 28 ms/tick for 2500 idle units, 64 ms marching |
| 3 | Each path search allocates per-tile arrays (~0.8 MB on a 100k-tile globe) | CPU, memory, latency | **Fixed** (see below). Was: a 2500-unit group order peaked at **1.96 GB** and took a 340–500 ms tick |
| 4 | The per-search expansion floor (`kMinExpansionsPerSearch` = 64) overrides the per-tick budget and starves long searches | CPU, latency | **Fixed** (see below). Was: a cross-continent order for ≥64 units took **347 ticks (17 s)** before anyone moved, at up to 50 ms/tick |
| 5 | Simulation commands wait for the next 20 Hz tick; in a match they also wait `InputDelay` = 3 ticks | Input latency | **Fixed** (see below). Was: clicks took 0–50 ms offline (mean ~22 ms measured), +150 ms more in a match |
| 6 | One draw call per visible facing arrow | CPU (render) | **Fixed** (see below). Was: 2695 draws with 2500 units selected, growing linearly |
| 7 | Combat: `std::set` rebuilt for every unit every tick, plus `EvaluateTickerComponents` | CPU (sim) | **Improved** (see below). Was: ~30 ms/tick in a 1000-unit battle |
| 8 | No frame cap or vsync: the game renders at ~4000 fps in the menu | Power, heat | Low (it lowers latency) |
| 9 | The globe mesh is 1.8M triangles at 36 B/vertex, one of the three attributes unused, with no LOD | GPU | Low on this GPU, a risk on integrated GPUs |
| 10 | Building the visual mesh is mostly noise sampling (402 ms of a 549 ms load) | CPU (load) | Low |

**The GPU is never the bottleneck on this machine.** bgfx's `waitRender` was 0 in every scenario, and the whole frame, globe included, ran in 0.25 ms. Every serious problem is simulation CPU time, and because of #1 each one becomes frame time and input latency.

## Fixes since this report

**#1, frames waiting on ticks.** `Application::Loop` no longer waits for the simulation every frame. A batch of ticks runs on the pool for as long as it needs, while frames go on rendering, polling input and updating the UI. Units are held at the last finished tick until the batch is done, and time that passes meanwhile is kept on the `SimClock`, up to its 5-tick cap. `RunTicks` (SimClock.h) ends a batch once it has taken longer than the game time it covers. When the simulation can't keep up, the game slows down instead of spiralling. The loop still waits for a running batch before the match or the session is replaced, and when the window closes.

**#2, range queries.** `RefreshUnitRanges` keeps one `SpatialIndex` per player, and a unit only queries the other players' indexes, so it never gathers its own army. `QueryRadius` no longer sorts its results: the only caller puts them into a `std::set`. The golden determinism hashes did not change.

After both fixes (same machine, same harnesses):

| Scenario | before | after |
|---|---|---|
| 2000 units marching, sim tick (`bench_sim`) | 37.4 ms | **1.8 ms** |
| 500 units marching, sim tick (`bench_sim`) | 4.3 ms | 0.38 ms |
| 2500 units idle in game, sim tick | 28.5 ms | 1.2 ms |
| 2500 units marching, frame mean / p95 | 321 / 344 ms | **2.8 / 3.6 ms** |
| 2500 units all selected, frame p95 | 28.4 ms | 2.6 ms |
| 1000-unit battle, frame p95 | 22.0 ms | 1.4 ms |
| 2500 group move order (pathing), frame max | 485 ms | 5.6 ms |

**#3 and #4, group orders.** One search now serves every unit sent to the same goal over the same ground. It runs backwards from the goal and stops once it has reached every waiting unit's tile, and each unit's route is read back along the tree it grew. A search keeps only the tiles it touches, in a hash map, rather than three arrays the size of the globe. `SearchesPerTick` caps how many searches a tick steps, so the 4096-expansion budget holds; past that number, searches take turns. A single search is about 2.4× slower per expansion than with arrays (3.4 ms against 1.4 ms to completion), but it is bounded by the same per-tick budget. The golden determinism hash was re-pinned on purpose, because the reverse search chooses slightly different routes (within the same bound of the shortest), and Linux reproduces the new value.

**#5, offline input latency.** Input is now polled at the top of the frame, before the main thread's inbox is dispatched and the frame is drawn, which takes a frame off every input path. Offline, commands no longer wait for the next tick: when no tick is due, the loop applies what is queued straight away (`WorldManager::ApplyCommandsNow`) and sends the render side the new selection. In a match, commands still go through lockstep and its 3-tick input delay. A click on the ground turns the selected units, which is shared game state, so every machine must agree on each player's selection.

| Scenario | before | after |
|---|---|---|
| 2000-unit cross-continent order, order tick (`bench_sim`) | 341 ms | **4.3 ms** |
| …ticks until every unit has a route | 347 (17.4 s) | **12 (0.6 s)** |
| …searching ticks, mean / max | 50.6 / 129 ms | 4.4 / 12 ms |
| 500-unit move order, first unit drawn moving | 131 ms | 34 ms |
| 2500-unit move order, first unit moving / every route found | 722 / 955 ms | **17 / 112 ms** |
| Select 500 units, command to banner drawn (mean) | 22 ms | **3.2 ms** (2 frames) |
| Select 2500 units (mean / max) | 50 / 55 ms | **7.0 / 10.2 ms** |

**#6, facing arrows.** `RenderSystem::CollectFacingArrows` moves every visible arrow's triangles into world space on the CPU once a frame and puts them end to end, one list per owner colour. `DrawViewPort` then draws each list in a single call. The transient vertex buffer was raised to 32 MB, which holds about 1.4 million arrow vertices.

**#7, battles.** Three changes, each found by profiling a sustained fight under callgrind. A fight here means power 0.5, so armies stay alive; the earlier `bench_sim` battle used power 25, where most units die within a few ticks, and so it understated the cost.

- `RangeCacheComponent` keeps a `std::vector` from tick to tick instead of rebuilding a `std::set` for every unit.
- The vector is no longer sorted. `SpatialIndex::QueryRadius` now answers in an order that depends only on what was inserted and in what order. A narrow query reads its cells in X, Y, Z order; a wide one reads them in the order they were first filled, not the hash map's, which differs between standard libraries. Sorting hundreds of enemies per unit per tick had been about half the tick.
- The combat loop looks up its component pools (health, transform, facing, combat window, attacker claim) once, not once for each attacker–target pair. A unit hit by hundreds of attackers has its combat window reset in place, and an attacker is marked once after its swings.

The order in which combat visits the units in range can differ from before, but it is the same on every machine. The golden determinism hashes did not change, and Linux matches them. What remains is the game's rule itself: every unit strikes every enemy in range that it faces, about 250k pairs a tick at the height of a 1000-unit battle.

**#5 in a match.** Selecting, clearing a selection and path previews change only what this machine shows its own player. They now go on a separate inbox, `ECSHelper::LocalQueue`, which is never sent to the other peers. The main loop applies it between ticks (`WorldManager::ApplyLocalCommands`), in a match too, so a selection no longer waits for lockstep's 3-tick input delay. The one shared effect of a click is to turn the selected units towards the ground or an enemy. The click now queues that as a `FaceTowardsCommand` naming the units, which goes through lockstep like any other order, so every machine turns the same units whatever each one has selected. In a match, the facing still shows after the input delay; the selection highlight shows at once.

| Scenario | before | after |
|---|---|---|
| Draw calls, 2500 units selected | 2695 | **195** |
| Draw calls, 500 units selected | 695 | 195 |
| 1000-unit sustained fight, tick mean / p95 (`bench_sim`) | 8.6 / 30 ms | **3.5 / 12 ms** |
| 2000-unit sustained fight, tick mean / p95 (`bench_sim`) | 21 / 69 ms | 8.0 / 26 ms |
| 1000-unit battle in game, tick mean / p95 / max | 30.7 ms mean | **4.7 / 10.5 / 13 ms**, game speed 1.06× (99 ticks) |
| Select in a match, command to banner drawn | ~175–200 ms | **3–7 ms** (measured offline; the path is the same) |

Not yet checked by hand: none of the loop changes has been played with a mouse and a real window. The harnesses drive the game in-process with a hidden window. Still low severity and not changed: #8 (no frame cap), #9 (globe vertex format and LOD) and #10 (mesh build noise). The sections below describe the code as it was when the report was written.

## Method

### Machine

- AMD Ryzen 7 5700X3D (8 cores, 16 threads), 40 GB RAM
- NVIDIA GeForce RTX 5070 Ti (driver 32.0.15.9186), Direct3D 11 through bgfx
- Windows 11, MSVC 14.44, **RelWithDebInfo** (`/O2`). WSL2 Ubuntu with GCC 13 for Valgrind 3.22.

### Settings

The game's defaults: `NumSubdivisions` 100 (100,002 tiles), `VisualRefinement` 3, `PlanetRadius` 0.5, 1920×1080. The units used the `unit` blueprint's values: range 0.1, speed 0.3, health 100, and a "minor" tier banner.

### Tools

Three tools, used in turn:

1. **`bench_sim`**: a headless harness linked to the real `product` library, with no renderer. It times globe generation, A\*, ticks at 100, 500 and 2000/2500 units (idle, group move order, marching, battle), selection and banner layout. It was built on Windows (wall clock) and on Linux.
2. **Callgrind** (Valgrind, Linux RelWithDebInfo): one run per scenario, with `--collect-atstart=no --toggle-collect=<function>` so that each profile holds only the code under test (`WorldManager::Step()`, `Pathfinder::Step`, `Globe::Generate`, `Globe::BuildVisualMeshData`). Inclusive costs are quoted below as a share of each run.
3. **`bench_app`**: the whole game in-process on Windows, with its real window (hidden, as the tests use it), bgfx, RmlUi, instances and the thread pool. It replays `Application::Loop` with a timer around each stage and around each stage of `RenderSystem::RenderFrame`, and reads `bgfx::getStats()`. Input latency was measured by pushing synthetic events into SDL's own queue (`SDL_PushEvent`) and by sending commands where an instance sends them. No real mouse or keyboard input was used.

Peak memory was read as the Windows peak working set of `bench_sim`.

The harnesses are scratch code and are not in the repo. To repeat a measurement, use `tools/valgrind.sh callgrind` with a doctest filter, or `tools/profile_cpu.cmd`. A frame-stage breakdown like the one below is what Tracy's zones in `Application::Loop` show in a Debug build.

### Caveats

- The window was hidden, so present and compositor latency was not measured. bgfx's `gpuTimeBegin/End` spans the whole frame on the render thread, so it bounds GPU time from above rather than measuring it. `waitRender` is the reliable "GPU-bound" signal, and it was 0 throughout.
- Callgrind counts instructions, not time. It is about 50× slower than native, so read its numbers as shares, not milliseconds.

## 1. Loading: globe generation and the visual mesh

| Stage | Windows | Linux |
|---|---|---|
| `Globe::Generate(100)` → 100,002 tiles | 101 ms | 73 ms |
| `BuildVisualMeshData(3)` → 900,002 vertices, 1.8M triangles | 402 ms | 308 ms |
| Mesh size | 54.0 MB (32.4 MB VB, 21.6 MB IB) | |
| Start → playing with the globe drawn (in game) | 549 ms over 2866 frames | |
| Worst frame during load | 33 ms (the 54 MB `bgfx::copy` and upload in `UploadWaiting`) | |

Callgrind:

- **Generate:** `AssignElevationAndBiome` 48%, `FastNoiseLite::GetNoise` 45%, `BuildTilesFromMesh` 28% (its neighbour lambda 22%), `BuildSubdividedIcosahedron` 18%.
- **Mesh:** `GetNoise` **68%** (OpenSimplex2 56%), `ClimateAt` 42%, vector growth and allocation in `BuildVisualMeshData` about 12%, `RefineMesh` 5%, `WindOutward` 3%.

The build runs on a worker thread, so the game stays responsive while it loads. The one visible hitch is the 33 ms upload frame. This stage is fine as it stands. If loading ever needs to be faster, splitting the noise sampling across the thread pool would scale almost linearly, and reserving the output vectors would remove the reallocations.

## 2. Pathfinding

| Measurement | Windows |
|---|---|
| `LabelRegions` (once per mask per globe) | 2.0 ms |
| `BeginSearch` (allocates and fills `GScore`, `CameFrom`, `Closed` for every tile) | **0.145 ms and ~0.8 MB per search** |
| Random land→land A\*, run to completion | mean 1.38 ms, p95 4.5, max 6.2 ms |
| `CastRay` | 0.52 µs |

Callgrind of `Pathfinder::Step`: heap operations (`priority_queue` push and pop) ~35%, `GetDisplacedVertexPosition` 13.5% (the surface position is recomputed every time a neighbour is relaxed), `vector<bool>` access 6.6%.

### Group move orders: bottlenecks #3 and #4

`InteractionWheel::CommitPathPreview` sends one `MoveUnitCommand` per selected unit, and each one calls `BeginSearch`:

| Units ordered | Order tick | Peak memory |
|---|---|---|
| 100 | 17.5 ms | |
| 500 | 86 ms | |
| 2000 | 341 ms | |
| 2500 | up to 497 ms | **1.96 GB** (an idle world peaks at 27 MB) |

The cost is all in the allocation and fill: callgrind puts 16% of the order run in `BeginSearch` itself.

`ExpansionsPerSearch` returns `max(64, 4096 / searches)`. From 64 searches up, the floor wins. Two things follow:

- The per-tick budget no longer holds. 2000 searches × 64 expansions = 128k expansions, which made searching ticks average **50.6 ms (max 129 ms)**, longer than the 50 ms tick.
- A cross-continent route (chord 1.05) needs ~22k expansions, so at 64 a tick it takes **347 ticks, 17.35 s of game time**. That figure was the same at 100, 500 and 2000 units. Every search gets an equal share, so they all finish at about the same moment, and **no unit moves until nearly all of them have a path**.

What to do about it:

- Search once per group and share the result: one A\* from the group's centre (or its lead) to the goal, with each unit pathing to the route's first tile. Alternatively, cache paths by start and goal region.
- Keep a pool of `AStarState` scratch buffers and reset only the tiles a search touched (or tag them with a generation counter), rather than `assign`ing all 100k tiles.
- Cache `GetTileSurfacePosition` in `Tile` (it is fixed once the globe is built).

## 3. Simulation ticks

Wall clock on Windows, `bench_sim` (same-owner clustered army unless noted):

| Scenario | 100 | 500 | 2000 | 2500 |
|---|---|---|---|---|
| Idle, scattered over the globe | 0.05 ms | 0.41 ms | 2.0 ms | 3.5 ms |
| Idle, one clustered army (in game) | | 3.6 ms | | **28.5 ms** |
| Army marching | 0.18 ms | 4.3 ms | 37.4 ms | **64–74 ms** |
| Two interleaved armies fighting | 0.11 ms | 0.34 ms (p95 3.9) | 1.3 ms (p95 13.9) | |
| Battle of 1000 (in game) | | | | 30.7 ms mean |
| `HashSimulation` (every tick in a match) | | | | 0.2 ms |

The tick period is **50 ms**. Anything above it means the simulation runs slower than real time.

### Range queries: bottleneck #2

Callgrind of `WorldManager::Step()`:

| Profile | `RefreshUnitRanges` | `SpatialIndex::QueryRadius` | sorting the query results | Other |
|---|---|---|---|---|
| idle, 2000 scattered | 84% | 89% (incl. hashing) | 10% | `BannersIn` 8% |
| order, 500 clustered | 77% | 60% | ~40% | `BeginSearch` 16% |
| march, 2000 clustered | **93%** | 76% | **~47%** | movement < 2% |
| battle, 1000 | 66% (`std::set` inserts 25%) | 29% | 13% | `EvaluateTickerComponents` 29%, `DestroyEntity` 6% |

The unit range is 0.1 on a globe of radius 0.5, which is about 18 tiles, or a disc of ~1000 tiles. Inside an army, every unit's query returns almost the whole army. `QueryRadius` then `std::sort`s that list, and `RefreshUnitRanges` throws away every same-owner result. With N clustered units that is about N² candidates and N sorts of N, so the cost is O(N² log N), almost all of it for friendly units that can't be targets. Walking itself (`AdvanceMovingEntities`) is under 2% of the tick.

What to do about it:

- Keep one index per owner (or skip the owner's own cells), so a unit only gathers enemies.
- Drop the `std::sort` in `QueryRadius`, or sort only when the caller needs a deterministic order. Order matters for lockstep, but the results already go into a `std::set`, which orders them anyway.
- Replace `RangeCacheComponent::EntitiesInRange` (`std::set`, rebuilt for every unit every tick) with a sorted `std::vector` that is reused, or store only the nearest target.
- Refresh ranges less often than every tick for units that haven't moved.

## 4. Frame structure: bottleneck #1

`Application::Loop` per frame: `AppQueue->Dispatch` → `RenderFrame` → submit ticks to the pool → `Input.Update` → `Instances.ReviseAndUpdate` → `StateUI` → **wait for the pool, ticks included** (`WaitForWorkers`).

The pool runs the ticks in parallel only with input, the instances and the state UI, which together take ~0.05 ms. **So a frame that runs a tick takes at least as long as the tick.** From `bench_app`:

| Scenario | frame mean | frame p95 | waitWorkers p95 | sim tick |
|---|---|---|---|---|
| Main menu | 0.18 ms | 0.26 | 0.02 | – |
| Empty globe | 0.26 ms | 0.39 | 0.03 | 0.008 |
| 500 units, idle | 0.43 ms | 0.49 | 0.02 | 3.7 |
| 2500 units, all selected | 4.2 ms | **28.4** | 26.5 | 26.8 |
| 1000 units fighting | 2.6 ms | **22.0** | 21.2 | 30.7 |
| 2500 group move order (pathing) | 191 ms | **487** | – | 191 (max 485) |
| 2500 units marching | **321 ms** | **344** | 341 | 64 |

The last row is a death spiral. A 64 ms tick is longer than the 50 ms it simulates, so every frame owes more than one tick, `SimClock` lets 5 run (`kMaxSimTicksPerFrame`), and each frame then takes 5 × 64 ms ≈ 320 ms. The game drops to **3 fps**, and the camera, the cursor and the UI all freeze with it, even though none of them need the simulation.

Even at a healthy 28 ms tick, the frame that runs it is 28 ms long, once every 50 ms. The result is a visible 20 Hz stutter in camera motion over a large army, while the average frame time looks fine (4 ms).

What to do about it:

- Let a tick overlap the next frames. The render side already draws from its own copies (`TickPositions`, the snapshot events), so the main thread only has to join the tick task before it submits the next one, not every frame. The render thread then keeps drawing interpolated frames while a tick runs.
- When the simulation can't keep up, slow game time down rather than running 5 ticks in one frame (an adaptive cap). Fixing #2 and #3 is what actually removes the long ticks.

## 5. Render CPU

`RenderFrame` stages, mean (p95), from `bench_app`:

| Stage | empty globe | 500 sel. | 500 sel. + orbiting | 2500 sel. | 2500 sel. + orbiting |
|---|---|---|---|---|---|
| `RenderQueue` dispatch | 0.000 | 0.001 | 0.001 | 0.006 | 0.009 (0.38 while 2500 march) |
| place units + pin bars/banners | 0.000 | 0.028 | 0.029 | 0.19 | 0.18 |
| indicators (RmlUi DOM updates) | 0.002 | 0.072 | 0.15 (0.33) | 0.19 | 0.22 (0.46) |
| draw viewports (+ RmlUi update/render) | 0.016 | 0.18 | 0.29 (0.54) | 0.64 | 0.76 (0.99) |
| `bgfx::frame` | 0.17 | 0.30 | 0.77 (1.7) | 0.87 | 1.42 (2.3) |
| **RenderFrame total** | **0.19** | **0.59** | **1.25 (2.5)** | **1.89** | **2.6 (3.9)** |
| draw calls | 2 | 695 | 582–695 | **2695** | 2595–2695 |
| bgfx render thread | 0.013 | 0.24 | 0.19 | 0.80 | 0.72 |

Things to note:

- **Draw calls grow with selected units (#6).** `DrawViewPort` submits each visible facing arrow as its own transient-buffer draw. 2500 selected units are 2500 draws plus ~190 for the RmlUi plates, captions and bars. Units already use one instanced draw per mesh, and arrows could too: one instanced draw of the arrow mesh with a per-instance transform and owner.
- The RmlUi overlay is capped at 64 banners and 32 bars per viewport, so its cost is bounded (~0.2 ms, 0.46 ms p95 while orbiting).
- `LayOutBanners` takes 0.03 ms for 775 banners. `BannersIn` copies a `std::string` caption per banner per tick (8% of an idle tick), which only matters at thousands of units.
- On the simulation side, click selection costs 0.16 ms and a whole-screen box select 0.10 ms at 2000 units. Neither matters.

## 6. GPU

- `waitRender` was 0.000 ms in every scenario. With bgfx's render thread, a GPU-bound frame shows up there. **The GPU is never the bottleneck on an RTX 5070 Ti.**
- An empty globe (1.8M triangles) runs at about 0.25 ms a frame: 4000 fps, with the GPU keeping pace.
- Risks on weaker hardware:
  - The whole globe is submitted every frame with no LOD and no hemisphere culling. Back-face culling saves fragment work, but all 900k vertices are still shaded.
  - The globe's vertex layout is position + **normal** + colour, all float3: 36 B/vertex. `vs_colour.sc` never reads the normal, so a third of the vertex fetch is wasted. Dropping it, and packing the colour as `Uint8` ×4 normalised, gives 16 B/vertex (32 MB → 14 MB of VB).
  - 54 MB of VRAM for the globe (32 B with IB) is fine on a dGPU. On an integrated GPU, a lower `VisualRefinement` (2 → 800k triangles) would be the first setting to expose.
- No frame cap and no vsync (`BGFX_RESET_NONE`): the menu runs at ~5500 fps and in game ~4000, keeping a CPU core and the GPU at 100%. That gives the lowest latency, but it is wasteful (and noisy) on a menu. A frame limiter, or a vsync option, is worth having (#8).

## 7. Input latency

### Camera (wheel zoom, orbit)

This path never touches the simulation. Measured: a wheel event pushed just before the poll moved the camera in the frame drawn **2 frames later**, 0.3 ms at 0.15 ms frames. The pipeline:

1. The event waits in SDL's queue until `Input.Update`, which runs **after** `RenderFrame`: 0–1 frame.
2. The instance turns it into `ChangeOrbitDepthEvent` on `AppQueue`, which is dispatched at the top of the next frame, and the next `RenderFrame` draws with it: +1 frame.
3. bgfx's render thread presents it on the following `bgfx::frame()`: +1 frame.
4. Then the swap chain queue (not measured with a hidden window).

That is about 2–3 frames, which is negligible at hundreds of fps. **But frames are only fast while ticks are cheap (#1).** With 28 ms ticks, one frame in two to three is 28 ms long, and with a marching army a frame is 320 ms, so camera input then takes ~0.6–1 s.

Polling input before `RenderFrame` in the loop would remove one frame from every path at no cost.

### Selection (click or box)

From the instance sending the command to a selected banner being drawn:

| Units | mean | p95 | max |
|---|---|---|---|
| 500 | 22 ms | 29 ms | 31 ms |
| 2500 | **50 ms** | 55 ms | 55 ms |

Commands wait for the next 20 Hz tick (0–50 ms, ~25 ms on average), then the tick's own duration (28 ms at 2500), then one frame for the render queue. In a lockstep match every command is also put off by `Lockstep::InputDelay` = 3 ticks, which adds **150 ms**, so a click there takes ~175–200 ms to show.

The selection itself needs nothing from the simulation to be shown. Ideas:

- Highlight the clicked unit or banner straight away on the render side, as a prediction, and confirm it when the tick reports back.
- Consider whether selection needs to be a lockstep command at all, since it doesn't change game state that other peers simulate.

### Move order

From the command being sent to the first unit being drawn moving:

| Units, goal ~40 tiles out | first unit moves | every path found |
|---|---|---|
| 500 | 131 ms | 138 ms |
| 2500 | 722 ms | 955 ms |
| ≥64 units, cross-continent goal (`bench_sim`) | ≈ when every path is found | **347 ticks ≈ 17 s** |

The pieces of that delay:

- the tick wait (0–50 ms)
- the order tick itself (`BeginSearch` × N: 86 ms at 500, up to 500 ms at 2500)
- the search ticks: the 64-expansion floor makes long orders take seconds (#4)
- the interpolation lag: units are drawn between the last two ticks, so motion shows up to one tick (50 ms) after the simulation moved them

### Path preview while dragging

Each new hovered tile sends a `PreviewPathCommand`, which is one `BeginSearch` (0.15 ms, 0.8 MB). Only the newest is kept per entity, so this is bounded, but it allocates and frees ~0.8 MB on every tile change while the player drags.

## Recommendations in order

1. **Stop the main thread waiting on ticks every frame** (#1). This cuts input latency and stutter whatever the simulation costs.
2. **Gather only enemies in `RefreshUnitRanges`, and drop the per-query sort** (#2). This is the largest CPU saving: about 90% of a large army's tick.
3. **Path once per group, reuse search buffers, and fix the expansion floor so the tick budget holds** (#3, #4). This removes the 2 GB spike, the half-second order tick and the 17 s wait.
4. **Poll input before rendering, and show selection on the render side straight away** (#5). This makes clicks feel immediate, online included.
5. **Draw facing arrows instanced** (#6).
6. **Use a vector rather than a `std::set` for units in range, and look at `EvaluateTickerComponents`** in battles (#7).
7. **Add a frame cap, slim the globe's vertex format and expose a refinement setting** (#8, #9).

For #1–#3, the deterministic doctests (DeterminismTests.cpp's golden hashes) are the guard. Any change to range gathering or path order must keep the result bit-identical across platforms, or the golden hash has to be re-pinned on purpose.
