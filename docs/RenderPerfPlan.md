<!-- Copyright (c) 2026 Henry Frodsham -->
# Render performance plan

December 2026. What to do about the most expensive features, and about the globe. **Built:** measuring, P1, G1, G2, P2, P3 and P4 (see Results). **Not built:** everything deferred. The rest of this document is the plan as it was made, with its measurements from before.

Measured with `tools/drive.py measure` on a Ryzen 5700X3D and an RTX 5070 Ti, Release, hidden 1920x1080 window, 120 fps cap, with another game running. Figures marked *est.* are predictions to be checked, not measurements.

## Results

Same machine and method, one viewport, before and after. "CPU" is the frame's mean less the time spent waiting for the frame cap.

| Step | Measure | Before | After | Target | |
|---|---|---|---|---|---|
| P1 | 2,681 units marching, worst render queue | 6.8 ms | 0.6-0.9 ms, once 2.2 | | |
| | the same, worst render frame | 7.4-8.3 ms | 1.3-3.6 ms | 3 ms | met in most runs |
| | the same, `sim/Movement` a tick | 1.06-1.6 ms | 0.43 ms | | |
| G1 | lens toggled, or another deposit picked: worst render frame | 9-21 ms | 0.7-1.0 ms | 2 ms | met |
| | the same, GPU p99 | 2.6 ms | 0.17 ms | | |
| | memory | 206 MB | 126 MB | | |
| G2 | globe at the default zoom, GPU | 0.17 ms | 0.06 ms | halved | met |
| | the same, zoomed right out | 0.17 ms | 0.11 ms | | |
| | four viewports (split screen), GPU | 0.63 ms | 0.05 ms | | |
| P2 | city preview, CPU a frame | 1.09 ms | 0.60 ms | 0.7 ms | met |
| | the same, UI draws | 113 | 2 | | |
| P3 | what 2,681 idle units add to a frame, CPU | 0.55 ms | 0.28 ms | 0.25 ms | just missed |
| P4 | road preview, worst tick | 9-10 ms | 2.6 ms | | |

What differs from the plan:

- **G1** needs no upload for another deposit either. Every deposit's richness is on the card from the start, four to a stream of 4 bytes a vertex, and a uniform picks one (`GlobeLens.h`).
- **G2** cuts by a grid on a cube round the globe (294 chunks, `GlobeChunks.h`) rather than by icosahedron faces, as a triangle's chunk then follows from its direction alone. It is sorted on the worker that builds the globe. Its CPU cost is lost in the noise, and screenshots at six zooms are the same.
- **P2.2** skips the change rather than the group: a caption, fit, colour or visibility that is already so does nothing, so there is nothing to refit.
- **P2.3** was worth it. Draws cost about 1.5 us each, and every changed caption also made and freed two buffers on the card. Now no piece of the UI has a buffer.
- **P3** keeps a list of the units that are moving in place of cached matrices: building the matrices is 0.04 ms, and it was visiting every unit that cost. 0.04 of the 0.28 is facing arrows, which are deferred.
- Drawing the houses of a settlement preview instanced was tried, gained nothing that could be measured, and was taken out.

**Cities at four players' scale** need nothing: 80 cities take 2.4 ms a tick when new (worst 4.7) and 0.9 ms after 16 minutes (worst 2.9).

**Two long frames**, of 382 and 119 ms, were seen once each while armies marched, and not in 16 further runs (worst 10.8 ms). In the second the main thread was waiting for the players' instances while a tick on another thread took four times its usual length, so the whole process was most likely held up from outside.

**Four armies** still take 11-13 ms a tick, nearly all of it `RefreshUnitRanges`, which is deferred. It is now the largest cost in the game by far.

**Split screen** (`s09_split_screen.json`): four viewports with an army and 20 cities take 0.62 ms of CPU and 0.05 ms of GPU a frame. The UI overlaps itself in viewports that narrow, as it did before any of this.

## The aim

Headroom for four players, not weaker graphics cards. There are two ways to play with four, and they cost different things:

- **Over a network** (lockstep): every machine simulates everyone's units and cities, and no machine runs a tick until all of them have sent theirs. So the slowest machine's tick is everybody's, and it has to hold four players' worth.
- **Split screen**: one machine also culls, submits and lays out the UI once for each viewport, so whatever a viewport costs is paid four times. This includes the globe.

**Combat is deferred**, and with it anything that feeds it: battles, `RefreshUnitRanges`, `EvaluateTickerComponents` and facing arrows.

### Four players now (`s08_four_players.json`)

3,047 units in four armies standing apart, simulated by one machine:

| | Mean tick | Worst | Largest part |
|---|---|---|---|
| Idle | 12 ms | 14 ms | `RefreshUnitRanges`, 11 ms |
| All ordered at once, marching | 14 ms | 21 ms | the same 10 ms, then movement 2.1, path searches 0.7 |

A tick has 50 ms, so it works, but one player's 2,681 units cost 0.8 ms idle. Most of the extra is one deferred item, described under Deferred.

## Where things stand

The worst average frame is 1.4 ms of CPU and 0.26 ms of GPU, with one viewport. Split screen hasn't been measured: see step 0.

| # | Offender | Measured | Cause |
|---|---|---|---|
| 1 | Lens toggle | 19-21 ms frame, 2.6 ms GPU | 900k colours worked out again and 10.8 MB sent, on every toggle |
| 2 | Large army marching | 0.52 ms/frame in the render queue, bursts of 6.8 ms; 1.6 ms/tick in movement (2,681 units) | 2 to 4 queued events per moving unit per tick |
| 3 | UI (city preview, market) | 0.9-1.1 ms/frame, 3-4 ms spikes | probably a draw per element; every group refitted whenever any text changes |
| 4 | Units standing still | 0.55 ms/frame over the empty globe (2,681 units) | every matrix rebuilt every frame, with string-keyed lookups per unit |
| 5 | Globe | 0.165 ms GPU, nearly all of the GPU's frame | all 1.8M triangles drawn, always |
| 6 | Road preview | 7-11 ms tick | a whole search of up to 20,000 expansions for each tile the cursor crosses |
| 7 | Battle (deferred) | 19 ms tick (1,372 v 1,372) | every unit strikes every enemy in range |

6 and 7 run on a pool thread within the 50 ms a tick has, so they don't lengthen a frame.

## The globe

What was measured, by setting `VisualRefinement`:

| Refinement | Triangles | GPU, default zoom | GPU, zoomed out | GPU, zoomed in |
|---|---|---|---|---|
| 1 | 0.2M | 0.033 ms | 0.023 ms | 0.032 ms |
| 2 | 0.8M | 0.094 ms | 0.093 ms | 0.095 ms |
| 3 (now) | 1.8M | 0.166 ms | 0.165 ms | 0.166 ms |

- The cost follows the triangle count and not what is on screen. Most of it is spent on ground that is off screen or on the far side.
- Refinement 1 blurs the biome borders close up. Zoomed right out it couldn't be told from 3 in reduced-size screenshots.
- On the CPU the globe is one draw and costs almost nothing. **A change that adds many draws could cost more CPU than the GPU time it saves here**, so chunks have to be few.

### G1. Smaller vertices, and the lens in the shader (also fixes offender 1)

A vertex colour is three floats today. Make it four bytes: the biome's colour in RGB, and in A the vertex's richness in the chosen deposit (already a byte, with 255 for none). A new `vs_globe.sc` works out the lens colour as `LensColourFor` does, from uniforms for the deposit's colour, its poor and rich ends, and whether the lens is on. It must be done in the vertex shader, so colours blend across a triangle as they do now.

- Turning the lens on or off changes a uniform: no repaint and no upload.
- Picking another deposit rewrites the A bytes and sends 3.6 MB rather than 10.8: *est.* 4-7 ms, from 19-21. If it still shows, send it in slices over a few frames.
- 24 bytes a vertex becomes 16, which saves 7 MB of video memory and the 10.8 MB `GlobePainted` copy.
- Only the globe's program uses `vs_colour.sc` now, so it can be replaced and not kept beside the new one.

**Done when** a toggle's worst frame is under 2 ms, and screenshots match with the lens off, on, and on each deposit, to within the rounding of 8-bit colour.

### G2. Draw only the chunks in view

Cut the sphere into 320 chunks (each icosahedron face into 16) by ordering the index buffer chunk by chunk. The vertices stay shared, so nothing can crack. Each frame, skip a chunk whose bounding sphere is outside `ViewFrustum`, or which is over the horizon allowing for the highest ground (`kHeightScale`). Neighbouring chunks that are both visible are contiguous in the buffer and go in one draw.

Worked out with the game's camera limits and field of view:

| Orbit, in globe radii | 320 chunks | 1,280 chunks |
|---|---|---|
| 1.43 (closest) | 66 drawn, 21% | 76, 6% |
| **1.54 (default)** | **88, 28%** | 206, 16% |
| 2.5 | 198, 62% | 718, 56% |
| 6.6 (furthest) | 232, 72% | 874, 68% |

320 is enough: 1,280 saves little more and needs far more draws. At the default zoom, *est.* 0.17 -> 0.06 ms for each viewport. It does little zoomed out.

The chunk list and the culling are plain functions with no bgfx in them, so doctest can cover them: every triangle is in exactly one chunk; a chunk with any vertex in view is never skipped, over many camera positions; and a camera at either zoom limit works.

**Done when** the GPU time at the default zoom has at least halved, `render/DrawViewPorts` + `render/bgfxFrame` rise by no more than 0.02 ms, and screenshots are pixel identical while orbiting.

### Dropped, as weaker hardware isn't the target

- **A coarser globe from far away.** Refinement 1's index list over the same vertices, once a tile is under about 4 pixels across: 0.165 -> *est.* 0.025 ms zoomed out. It is small and cheap to add if split screen turns out to need it.
- `VisualRefinement` as a quality setting, and reordering indices with meshoptimizer.

**Not worth doing:** tessellation, a depth pre-pass (the globe's shading is trivial) or streaming terrain.

## The other offenders

### P1. One movement event a tick

`AdvanceMovingEntities` queues `SetEntPositionEvent`, `FaceEntityEvent`, `RotateEntToSurfaceNormalEvent` and `UpdateFacingArrowOrientationEvent` for each unit, each one locking the queue going in, and the bus coming out. Send one `SyncUnitMotionEvent` with a vector of {unit, position, heading, up, whether it turned}, as `SyncUnitIndicatorsEvent` and `SyncUnitBannersEvent` already do. It is still an event through the queue (rules 1 and 5).

Only a unit's last heading and normal in a tick are ever drawn, so dropping those between is safe. The arrow is the exception: today it uses the normal from before the unit's last step. Using the final one is a tiny change, and more right.

*Est.* 3-5x less in `render/Queue`, and a good part of `sim/Movement`. **Done when** the marching army's worst frame is under 3 ms and the golden determinism hashes haven't changed.

### P2. The UI

1. **Report the draws first.** `DriveRunner` collects `UiDraws` and never prints it. Add it to `measure`, to confirm that draws are what makes `render/bgfxFrame` go from 0.17 to 0.46 ms with the market open.
2. **Refit only what moved.** The money text changes every tick, and `RefitGroupsNow` then lays out and measures every shown group: about 0.4 ms each time with a window open. Skip a group unless one of its members changed size, place or visibility. This is aimed at the 2-3 ms spikes.
3. **Batch the draws**, if 1 confirms it. In `RmlUiRenderer::RenderGeometry`, join consecutive pieces that share a texture, scissor and transform into one transient buffer. Boxes and text alternate, so a box has to be drawable with the font's texture bound: mark it with a UV outside 0-1 that `fs_rml.sc` reads as white. RmlUi's order must be kept.

**Done when** the city preview is under 0.7 ms a frame and `drive.py ui` geometry dumps are unchanged.

### P3. Units that aren't moving

- Keep each unit's matrix, and rebuild it only when it moved or turned.
- Look a mesh up once, when the unit gets it, not by string for every unit every frame (`CollectUnitInstances` does it twice).
- `PinUnitIndicators` copies every entry every frame. Work on the snapshot in place.

**Done when** 2,681 idle units add under 0.25 ms (0.55 now).

### P4. Ticks

- **Road preview:** answer only the newest `PreviewRoadCommand` waiting, and step its search within a budget each tick, as unit path previews do (`AdvancePathPreviewRequests`). The line may appear a tick or two later. The order itself still plans in one go, so the road built is unchanged.
- **Cities and caravans** haven't been measured at four players' worth. `sim/Caravans` and `sim/PathSearches` rise with the caravan count, so measure 60 or more cities before choosing what to do.

## Deferred

- **`RefreshUnitRanges`, the largest cost with four players.** A compact army fills fewer than 27 cells of the `SpatialIndex`, so `QueryRadius` takes its "read every cell there is" path and tests the distance to every enemy unit on the globe: 11 ms a tick for armies nowhere near each other. Skipping the cells outside the query's box on that path should remove nearly all of it, with the same answers in the same order, so no determinism hash moves. It is a few lines and changes no rule of combat: **the first thing to pick up when combat is back on the table.**
- **Battles:** every unit strikes every enemy in range. Capping that is a design decision.
- **Facing arrows:** draw them instanced, as units are, in place of moving every vertex on the CPU (0.27 ms/frame in a large battle).

## Order

| Step | Why then | Size | Risk |
|---|---|---|---|
| 0. Measuring | GPU times, honest scenarios, four players | small | none |
| 1. P1 | every machine pays it for every player's army | small | low |
| 2. G1 | the only hitch a player can see now | medium | low |
| 3. P3 | paid for each unit, and partly for each viewport | medium | low |
| 4. P2.1, P2.2 | each viewport has its own UI | small | medium: layout |
| 5. P4 | road preview, then cities at four players' scale | medium | low |
| 6. G2 | only if split screen shows the globe matters | medium | low |
| 7. P2.3 | if the draw counts say so | medium | medium |

**Step 0 is done**, but for two things: `drive.py` can't open split screen yet, so what a viewport costs is unknown, and there is no scenario with four players' cities.

Each step is a commit of its own, with `measure` before and after, tests, and the Windows and Linux builds (rules 4, 8 and 12). Shader changes need both builds. New buffers get a memcheck run. If a step misses its "done when", take it out rather than keep the complexity.
