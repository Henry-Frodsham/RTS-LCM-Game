<!-- Copyright (c) 2026 Henry Frodsham -->
# Performance work on `perf_overnight`

Measured with `tools/drive.py` (see `Driving.md`): Release build, Ryzen 5700X3D,
RTX 5070 Ti, hidden 1920x1080 window. Everything here keeps what is drawn and
what the simulation does identical: the determinism golden hashes pass, and UI
geometry dumps (`drive.py ui`) were compared before and after.

## Where the time goes (before any change)

| Cost | Figure |
|------|--------|
| frame, menu / in game | 0.19 ms / 0.26 ms (about 5000 / 3900 fps) |
| of which `render/bgfxFrame` + `DrawViewPorts` | about 0.25 ms |
| orbit, zoom, 1500 marching units | frame time hardly moves |
| UI windows open (market, buildings) | `DrawViewPorts` 0.16 ms, UI draw 0.1 ms |
| sim tick, idle / 1500 units marching | 0.01 ms / 0.18 ms (p99 1.7) |
| `sim/Caravans` with 30-40 cities | 2.0 ms a tick while the trip lengths are found, then about 0 |
| main loop CPU use | about 1.55 cores: no vsync, no cap |
| memory | 86 MB menu, ~195 MB in game, +160 MB when the first entity is drawn |

The game was already cheap per frame. What stood out were hitches: single
frames a hundred times the average, when the UI changed or the lens toggled.

## Changes

| Commit | Change | Effect |
|--------|--------|--------|
| group refit batching | `OverlayController::BeginBatch/EndBatch`: a render-queue dispatch fits each overlay's groups once, not once per event | opening the buildings window 42 -> 3.3 ms worst frame (close 19 -> 1.2); market open 38 -> ~7-16 ms (close 17 -> 1.9) |
| fit batching | panel-to-text fits in a batch wait for its end and share one layout | selecting a city 16.3 -> 1.1 ms worst frame |
| lens repaint | globe positions static, colours a separate dynamic buffer; recolour through a 256-entry richness table; reuse the buffer | lens toggle 34 -> 9-16 ms worst frame; 3x fewer bytes uploaded |
| `--max-fps N` | opt-in frame cap (default unlimited, so nothing visible changes) | 60 fps: CPU use 1.55 cores -> 0.01 cores |

## Tools added

- `--drive DIR` and `tools/drive.py`: an LLM (or script) plays the game through
  its own event queue: click UI elements by name, keys, drags, wheel, populate,
  select, order moves, `measure` frame/tick statistics and per-zone costs,
  `screenshot` (read back from the GPU, never the desktop).
- `PERF_ZONE("category/Name")` (`core/PerfZones.h`): a profiler zone that works
  in Release and costs one relaxed load when not recording.
- `tools/scenarios/*.json`: menus, globe camera, units, cities, city windows,
  single actions. `drive.py bench FILE` prints the tables.

## Looked at, left alone

- `sim/Caravans`: a fixed budget of pathfinder expansions a tick (0.5 us each).
  Raising it would change when caravans start trading, i.e. the simulation.
- The +160 MB at the first drawn entity looks like the graphics driver building
  its pipeline for the unit shader, not game allocations (each further 1000
  units adds under 1 MB). Not verified.
- Remaining UI hitch: the first time a big window opens, about 15 ms, probably
  glyph generation for the font.
