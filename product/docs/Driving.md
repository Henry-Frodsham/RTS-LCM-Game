# Driving the game from outside

`tools/drive.py` plays and measures the running game, so a script, or an LLM working through a terminal, can press the UI, set up a world and read back what each feature costs. It is how the numbers in PerformanceWork.md were taken.

The game is started with `--drive DIR`. It then opens its window **hidden** (it never takes focus, and is never shown), reads JSON commands from `DIR/commands.jsonl` and answers each with a line in `DIR/results.jsonl`. Input goes in as SDL events in the game's own queue, never through the desktop: nothing moves the real mouse, and no screen is captured. It is safe to run while somebody is using the machine. The code is `application/DriveRunner.cpp`.

## Quick start

```
python tools/drive.py start                 # copies x64/Release to drive_run/ and launches it
python tools/drive.py ui                    # what is on screen, with names, boxes and text
python tools/drive.py click element=menu_play_1
python tools/drive.py click element=lobby_apply_1
python tools/drive.py wait state=GAME
python tools/drive.py measure frames=600 label=idle
python tools/drive.py stop
```

`drive.py bench tools/scenarios/FILE.json` starts a fresh game, runs a whole script of commands and stops it. Commands in a script are objects in a JSON list: `{"cmd": "click", "element": "menu_play_1"}`. A script stops at the first command that fails unless that command has `"optional": true`.

Build Release first (`x64\Release`), which keeps its symbols and has no Tracy. `--config Debug` plays the Debug build instead.

## Commands

A command that takes time (`wait`, `drag`, `measure`, ...) holds the ones behind it, so a script runs in order. Every answer has `"ok"`, and `"error"` if it failed.

| command | arguments | does |
|---|---|---|
| `state` | | app state (MENU, LOBBY, LOADING, GAME, PAUSE, ...), frame and tick counts, memory |
| `ui` | `filter` | every element showing, as name, kind, pixel box `[x, y, w, h]` and the text in it. `filter` keeps names or text containing it |
| `click` | `element` or `x`,`y`; `button` left/right | a press and release at the centre of the element |
| `key` | `key` (SDL name, `W`, `Escape`, `ctrl+s`); `frames` held | a key press |
| `move` | `x`, `y` | the cursor, in window pixels |
| `wheel` | `dy` | the mouse wheel |
| `drag` | `from`, `to`, `frames`, `button` | press at `from`, move to `to` over `frames` frames, release |
| `type` | `text` | text input, as to a focused text box |
| `wait` | `frames`, `seconds`, `state`, `element`, `element_gone`; `timeout` | holds until it comes true |
| `new_game` | `seats` 1 to 8 | from the menu: opens the lobby, starts the game and waits until it is playable (`load_s` in the answer). with more than one seat, virtual pads join and the game is split screen |
| `populate` | `blueprint`, `count`, `seed`, `player` | queues `count` of a blueprint at random places its biomes allow (units without a city to train them, cities as a player would found them) |
| `money` | `amount`, `player` | adds money |
| `speed` | `factor` | runs the game faster than the clock, 0 to 64 |
| `world` | `full` | tick, state hash, counts of cities, units and caravans, money. `full` adds every city's books |
| `measure` | `frames` or `seconds`, `label`, `zones` | see below |
| `quit` | | closes the game |

## Measuring

`measure` records for a number of frames and answers with:

- `frame_ms`: the whole frame, as the main loop sees it, with mean, p50, p95, p99 and max. This is what a player feels.
- `render_ms`, `render_queue_ms`, `ui_update_ms`, `ui_render_ms`: the render system's own split of the frame.
- `ui_draws`: how many draws the UI made in a frame, a count and not a time.
- `tick_ms`: how long each simulation tick took, which runs on a pool thread beside the frames. `tick_ms_per_second` is how much of a core the simulation takes (a tick is due 20 times a second, so 50 would be all of it).
- `gpu_ms`: how long the graphics card spent drawing a frame, from its own clock, with `gpu_scene_ms` (globe, units, roads, previews) and `gpu_ui_ms` making it up. `gpu_frames` is how many frames gave a time; 0 means the card or driver has no timers. To price one feature, measure with and without it and take the difference. Compare `p50`: another program using the card can stretch a frame. Not counted: uploads to the card (a lens toggle's colours, say) and presenting the frame.
- `memory_mb`: working set at the start and the end.
- `zones`: every `PERF_ZONE` that ran, busiest first, with milliseconds per frame, per call, calls and the slowest call. Zones add up from every thread, are inclusive of the zones inside them, and are grouped by the part of the name before the `/`: `frame/` (the main loop's stages), `sim/` (each system in a tick), `render/` and `ui/`.

### Adding a zone

`#include "core/PerfZones.h"` and write `PERF_ZONE("sim/Thing");` at the top of the block to time. It costs one relaxed atomic load when no measure is running, so it can stay in. Unlike Tracy's zones (Debug only, see Profiling.md) it works in Release, which is the build worth measuring.

## Scenarios

`tools/scenarios/` holds scripts that put the game in a situation and measure it, one feature at a time. `tools/scenarios/README.md` lists them.

## Limits

- The window is hidden and bgfx still presents to it, so the GPU's work is real, but compositor and display latency are not measured.
- UI boxes come from the overlay model, and are right for a one-viewport game: in split screen, `click` with `x`,`y`.
- Clicks land in the frame after they are injected, like a real mouse's; click-to-effect latency has a frame or two in it.
