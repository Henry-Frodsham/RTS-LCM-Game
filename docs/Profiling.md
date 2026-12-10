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

## What to look at

- A change to something that runs every frame or every tick: CPU Usage or callgrind over the tests that exercise it, before and after.
- A change that allocates, or that holds something across frames: two Memory Usage snapshots with the change exercised in between, or a memcheck run.
- Threads: the inboxes (rule 1) mean any data handed across a thread is a queued event. A queue that is only ever filled shows up as steady heap growth in Memory Usage or massif.
