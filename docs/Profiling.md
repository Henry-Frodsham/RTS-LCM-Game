# Profiling

AGENTS.md rule 4 asks that a change which might leak memory or slow the game down be checked with a profiler. Which one to use depends on the platform.

## Windows: Visual Studio 2022's profiler

Visual Studio 2022 Community has a profiler built in, so there is no plugin to install. Open it with Debug > Performance Profiler (Alt+F2) on the Release configuration. Release keeps its symbols, so function names show.

- **CPU Usage**: where the time goes, as a call tree, hot path and flame graph. Start the game from the profiler, play the part in question, then stop.
- **Memory Usage**: take a heap snapshot, play, then take another. The difference between them lists every allocation still alive, with its call stack. This is how to find a leak on Windows.

CPU Usage also runs without the IDE, which suits an agent or a script:

```bat
tools\profile_cpu.cmd                    rem the tests
tools\profile_cpu.cmd application.exe    rem the game: play, then close it
tools\profile_cpu.cmd tests.exe -tc="Wheel*"
```

The script uses `VSDiagnostics.exe`, the collector that ships with Visual Studio. It waits for the program to exit, then writes `<program>_cpu.diagsession` beside it. Open that file in Visual Studio to read it. Memory Usage has no command-line collector, so it is IDE only.

## Linux: Valgrind

The Valgrind tools cover the same two questions (see LinuxBuild.md):

- `tools/valgrind.sh callgrind`: CPU, read with kcachegrind
- `tools/valgrind.sh massif`: heap growth over time, read with ms_print
- `tools/valgrind.sh`: memcheck, which reports leaks and invalid memory use, and is also the pre-merge check for rule 2

## Frame timing in a Debug build

Two tools help judge how the frame's time is spent, and both are in Debug builds only.

### bgfx's frame stats overlay

Set `"DebugFrameStats": true` in `config/custom/VideoSettings.json`, or in `config/default` to turn it on for every run. bgfx then draws its stats over the game: CPU and GPU frame time, the time the CPU waited for the GPU, draw calls, and which renderer it chose. If the GPU time is far below the CPU time, the game is held back by the CPU, not the graphics card. A Release build ignores the setting.

The frame rate stays locked to the monitor while the graphics driver forces vsync. The game asks for none (`BGFX_RESET_NONE`), so turn off vsync and any frame limit in the driver's settings for `application.exe`. Intel's PresentMon shows whether frames are still waiting on the display. Either way, judge frames in milliseconds, not frames per second.

### Tracy

[Tracy](https://github.com/wolfpld/tracy), from vcpkg, is linked into the Debug game (not the tests). `Application::Loop` marks each frame and each stage of it as a zone: `RenderFrame`, `InputUpdate`, `InstancesUpdate`, `StateUI`, and `WaitForWorkers`, which is the main thread idle while the pool finishes. On the pool threads it marks `SimTicks`, each `SimTick` inside it, and `InputAnalysis`. The timeline shows which thread each frame waited on, and the frame time histogram shows how evenly frames come.

1. Get the Tracy viewer at the same version as vcpkg's client, 0.11.1 at the current baseline (see `vcpkg_installed/*/share/tracy/vcpkg.spdx.json`). On Windows, take `Tracy-0.11.1.7z` from the project's GitHub releases. On Linux, build `profiler/` from the v0.11.1 source.
2. Run the Debug game, then press Connect in the viewer. Capture is on demand: nothing is recorded or kept until a viewer connects, so a Debug run without one doesn't use any more memory.

`RenderSystem` also times its own frame (`RenderTimings`), and `Application::Loop` plots it after `RenderFrame`: `RenderQueueMs` (the render queue's events, overlay edits included), `UiUpdateMs` (RmlUi layout, all contexts), `UiRenderMs` (RmlUi's draws handed to bgfx), `UiDraws` (how many) and `RenderFrameMs` (the whole of it). Compare them against `RenderFrame` in the timeline to see how much of a frame is the UI: a high `UiDraws` points at batching, a high `UiUpdateMs` at layout being dirtied every frame.

To time something else, add `ZoneScopedN("Name");` from `<tracy/Tracy.hpp>` at the start of a block in `application/`. Code in `src/` and `engine/` is also built into the tests, which run under Valgrind, and so it has no zones.

## What to look at

- A change to something that runs every frame or every tick: CPU Usage or callgrind over the tests that exercise it, before and after.
- A change that allocates, or that holds something across frames: two Memory Usage snapshots with the change exercised in between, or a memcheck run.
- Threads: the inboxes (rule 1) mean any data handed across a thread is a queued event. A queue that is only ever filled shows up as steady heap growth in Memory Usage or massif.
