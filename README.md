PROJECT GENERAL DESCRIPTION

A real time strategy game for several players, on one machine (split screen, a seat per keyboard and mouse or gamepad) or across several (deterministic lockstep over ENet, each machine with its own seats).
The map is a geodesic sphere of varying biomes and terrain, procedurally generated with FastNoise Lite.
In its current prototype state the game has cities and generic units: cities produce units, units are moved along A* paths and fight, and the UI shows health bars, unit facing, an interaction wheel and the menus.

TECHNICAL OVERVIEW

The game is built to keep latency low with many players and entities. The simulation is an entity component system (EnTT) stepped on a fixed tick on its own thread, and it changes only through commands (product/SimCommand.h), applied in one fixed order. That makes it deterministic: the same commands from the same start give the same state, which is what lets machines run it in lockstep and compare hashes of it to catch a desync (product/Lockstep.h, product/StateHash.h). Threads talk only through event queues (product/EventQueue.h). Game logic knows nothing of the renderer, the platform or the input devices.

See documents/SoftRestartPlan.md for how the game got to its current shape, and AGENTS.md for the rules code in this repository follows.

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

FastNoise Lite and the DejaVu fonts are in product/Vendor/.

DIRECTORY STRUCTURE

documents/ - project documents: reports, the soft restart plan, the Linux build and profiling guides

product/ - the code (product.sln, and CMakeLists.txt for Linux)
product/application/ - the executable
product/tests/ - the doctest unit tests
product/shaders/ - bgfx shader sources, compiled into resources/shaders/ by the build
product/resources/ - entity and globe assets, copied beside the executable
product/config/default - the default config files, used when a player has no config of their own
product/config/custom - player specific config files, named InputSettings{PlayerID} and so on
product/tools/ - Valgrind and profiling scripts
product/Vendor/ - third party code that isn't in vcpkg, each with its licence

BUILDING ON WINDOWS

* Install Visual Studio 2022 with the C++ workload, and vcpkg integrated with it (vcpkg integrate install).
* Install cpplint: pip install cpplint. The prebuild step lints the code.
* Open product/product.sln. "product" is a static library, "application" the game and "tests" the unit tests.
* Build. vcpkg installs every dependency the first time, which takes a while.
* Run application or tests from the output directory (x64/Debug or x64/Release): set each project's debugging working directory to $(OutDir). The build copies the resources, config and compiled shaders there.

BUILDING ON LINUX

See documents/LinuxBuild.md: cmake --preset linux-debug, then cmake --build --preset linux-debug, from product/. tools/valgrind.sh runs the tests under Valgrind.

PLAYING ONLINE

One machine hosts and the rest join, from the command line, before the window opens:

* application --host 2              hosts a match of 2 machines, itself included (2 to 16), on UDP port 7777
* application --join 192.168.1.20   joins the match that machine is hosting
* --port P on both picks another port

The host waits up to five minutes for everyone to join, then the game opens on every machine. Every machine builds the host's globe, whatever its own globe options say. The host's port must be reachable: open UDP 7777 in its firewall, and forward it on its router to play over the internet. If a machine leaves, the rest play on without it. If the machines ever fall out of step, the console says so (error 4038).

THIRD PARTY LIBRARIES

Each library the game links is credited by a licence file in product/ (product/<Name>License.txt), or beside it in product/Vendor/. None restricts commercial redistribution.

The UI is laid out by RmlUi (MIT), which draws its text with FreeType. Portions of this software are copyright © 2025 The FreeType Project (www.freetype.org). All rights reserved.
