PROJECT GENERAL DESCRIPTION

A real time strategy game for several players, on one machine (split screen, a seat per keyboard and mouse or gamepad) or across several (deterministic lockstep over ENet, each machine with its own seats).
The map is a geodesic sphere of varying biomes and terrain, procedurally generated with FastNoise Lite.
In its current prototype state the game has cities and generic units: cities produce units, units are moved along A* paths and fight, and the UI shows health bars, unit facing, an interaction wheel and the menus.

TECHNICAL OVERVIEW

The game is built to keep latency low with many players and entities. The simulation is an entity component system (EnTT) stepped on a fixed tick on its own thread, and it changes only through commands (product/src/sim/SimCommand.h), applied in one fixed order. That makes it deterministic: the same commands from the same start give the same state, which is what lets machines run it in lockstep and compare hashes of it to catch a desync (product/src/net/Lockstep.h, product/src/sim/StateHash.h). Threads talk only through event queues (product/src/core/EventQueue.h). Game logic knows nothing of the renderer, the platform or the input devices.

See docs/SoftRestartPlan.md for how the game got to its current shape, and AGENTS.md for the rules code in this repository follows.

TECHNOLOGIES (all installed and version pinned by vcpkg, see product/vcpkg.json)

- SDL3: windows, input and gamepads
- bgfx: rendering, Direct3D 11 on Windows and OpenGL on Linux, with shaders compiled by its shaderc at build time
- RmlUi: UI layout and drawing, with FreeType for text
- cgltf: glTF meshes
- EnTT: entity component system
- Eigen: the matrices of the resource entity action pattern
- doctest: unit tests
- fmt: string formatting
- nlohmann json: config files
- bshoshany thread pool: the worker threads
- ENet: the network, reliable UDP

FastNoise Lite and the UI's fonts (Marcellus, DejaVu Sans as its fallback) are in product/Vendor/, each with its licence.

DIRECTORY STRUCTURE

docs/ - the soft restart plan, the save and load plan, and the Linux build and profiling guides

product/ - the code (product.sln, and CMakeLists.txt for Linux; msvc/ holds the settings the Visual Studio projects share)
product/engine/ - the engine, a library that knows nothing of this game: events, errors, config and maths (core), the renderer, the UI's widgets, input devices, lockstep and the network, and its own shaders
product/src/ - the game's library, by module: sim (the deterministic simulation), net (commands and matches), render (the world's scene), ui (the game's windows), input, core and instance (each player's thread)
product/application/ - the executable
product/tests/ - the doctest unit tests
product/shaders/ - the game's bgfx shader sources, compiled into resources/shaders/ by the build
product/resources/ - entity and globe assets, copied beside the executable
product/config/default - the default config files, used when a player has no config of their own
product/config/custom - player specific config files, named InputSettings{PlayerID} and so on
product/tools/ - the local pipeline, and the Linux, Valgrind, ThreadSanitizer and profiling scripts
product/Vendor/ - third party code that isn't in vcpkg, each with its licence

BUILDING ON WINDOWS

* Install Visual Studio 2022 with the C++ workload, and vcpkg integrated with it (vcpkg integrate install).
* Install cpplint: pip install cpplint. The local pipeline lints the code (see below).
* Open product/product.sln. "engine" and "product" (the game's own code, built on the engine) are static libraries, "application" the game and "tests" the unit tests.
* Build. vcpkg installs every dependency the first time, which takes a while.
* Run application or tests from the output directory (x64/Debug or x64/Release): set each project's debugging working directory to $(OutDir). The build copies the resources, config and compiled shaders there.

BUILDING ON LINUX

See docs/LinuxBuild.md: cmake --preset linux-debug, then cmake --build --preset linux-debug, from product/. tools/valgrind.sh runs the tests under Valgrind, and tools/linux.sh linux-tsan under ThreadSanitizer.

THE LOCAL PIPELINE

product/tools/pipeline.ps1 runs everything a branch must pass before it is merged, on this machine, never in the cloud: cpplint, a check that the simulation uses no platform specific maths, a check that the engine names nothing of the game, the Windows build and tests, and the Linux build and tests in WSL. -Tsan adds ThreadSanitizer, -Valgrind a memcheck run, and -Full both and the Release build. The tests pin a globe and a battle to golden hashes (product/tests/DeterminismTests.cpp), so both platforms passing means they compute the same game, bit for bit, as lockstep needs.

PLAYING ONLINE

One machine hosts and the rest join, from the main menu's host and join buttons. They read the NetSettings config: a config/custom/NetSettings.json in the output directory overrides any of config/default/NetSettings.json's keys:

* HostAddress   the host's address, for join (on a LAN, the host's IPv4 address from ipconfig)
* Port          the UDP port, 7777 by default
* Machines      how many machines host waits for, itself included (2 to 16). The options page has a slider for it

The command line does the same, straight from launch: application --host 2, or application --join 192.168.1.20, with --port P on either.

The lobby shows how many machines are in. When the last one joins, the match starts: every machine's seats are settled then (plug in and join with pads before that, since no new seat can join once the game has started), the host's players are numbered first and each machine's follow, and the game loads on every machine. Every machine builds the host's globe, whatever its own globe options say. The host's port must be reachable: open UDP 7777 in its firewall, and forward it on its router to play over the internet. If a machine leaves the lobby, the host waits for another; if one leaves the match, the rest play on without it. If the machines ever fall out of step, the console says so (error 4038).

THIRD PARTY LIBRARIES

Each library the game links is credited by a licence file in product/licenses/ (<Name>License.txt), or beside it in product/Vendor/. None restricts commercial redistribution.

The UI is laid out by RmlUi (MIT), which draws its text with FreeType. Portions of this software are copyright © 2025 The FreeType Project (www.freetype.org). All rights reserved.
