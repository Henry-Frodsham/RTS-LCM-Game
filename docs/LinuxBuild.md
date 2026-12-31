# Building on Linux

`product.sln` is the Windows build. `product/CMakeLists.txt` builds the same sources on Linux, from the same vcpkg manifest (`product/vcpkg.json`). On Linux the game draws with bgfx's OpenGL backend, in an X11 or Wayland window, whichever SDL opens. The shaders are compiled to GLSL into `resources/shaders/glsl`, beside the Direct3D 11 ones the Windows build makes in `dx11`.

These steps are for Ubuntu 24.04, natively or under WSL.

## Once per machine

1. Install the system packages. vcpkg builds every library the game uses, but it does not build compilers or windowing. SDL3 and bgfx need the X11, Wayland and OpenGL headers from the system. Update the package lists first: stale lists ask the mirror for versions it has since replaced, and the install stops partway through:

   ```sh
   sudo apt update
   sudo apt install build-essential cmake ninja-build pkg-config git curl zip unzip tar \
     autoconf automake libtool python3 valgrind \
     libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxfixes-dev libxi-dev \
     libxss-dev libxtst-dev libxkbcommon-dev libwayland-dev libdecor-0-dev \
     libegl1-mesa-dev libgl1-mesa-dev libgles2-mesa-dev libdrm-dev libgbm-dev \
     libdbus-1-dev libibus-1.0-dev libudev-dev
   ```

2. Clone and bootstrap vcpkg, and point `VCPKG_ROOT` at it (add the export to `~/.bashrc`):

   ```sh
   git clone https://github.com/microsoft/vcpkg.git ~/vcpkg
   ~/vcpkg/bootstrap-vcpkg.sh -disableMetrics
   export VCPKG_ROOT=~/vcpkg
   ```

3. For the lint target, install cpplint: `pipx install cpplint`.

## Building and testing

From `product/`:

```sh
cmake --preset linux-debug          # the first run builds every dependency: about 45 minutes under WSL
cmake --build --preset linux-debug
ctest --preset linux-debug          # or run build/linux-debug/tests directly
```

The tests open the game window, so they need a display: a desktop session, or WSLg under WSL, which Windows 11 provides. Under WSL, Mesa draws in software, which is enough for the tests.

The game is `build/linux-debug/application`. Run it from that folder, because it reads `resources/` and `config/` relative to where it runs, as on Windows. `linux-release` is the same build with optimisation and debug symbols, which is the one to profile.

`cmake --build --preset linux-debug --target lint` runs cpplint over every source. This is the same check the Visual Studio build runs before compiling.

## Valgrind

AGENTS.md rule 2 asks for a Valgrind run on a branch before it is merged to production. After a `linux-debug` build:

```sh
tools/valgrind.sh                 # memcheck over the whole test suite
tools/valgrind.sh memcheck -tc="Wheel*"   # just some tests
tools/valgrind.sh callgrind       # CPU profile, open callgrind.out.* in kcachegrind
tools/valgrind.sh massif          # heap profile, read massif.out.* with ms_print
```

A memcheck run of the whole suite takes about ten minutes. It writes `build/linux-debug/memcheck.log`. It exits with status 1 on any invalid memory access or definite leak, so a script can use it to block a merge. Findings that come from system libraries rather than the game go in `tools/valgrind.supp`, each with a note saying whose it is.

## Adding a source file

CMake globs `engine/src/` and `src/` (recursively), `application/` and `tests/`. The Visual Studio projects list their files, so add a new one to the project it belongs to. Code includes headers by module: the game's as `#include "sim/Globe.h"`, from `src/`, and the engine's as `#include "engine/core/EventBus.h"`, from `engine/src/`. The engine can't include the game's.

Compiler settings live in `msvc/Common.props` for Visual Studio and at the top of `CMakeLists.txt` for CMake. Change them together: the floating point settings in particular keep the simulation's arithmetic identical on both, which lockstep depends on.

## ThreadSanitizer

`tools/linux.sh linux-tsan` builds the tests with ThreadSanitizer and runs them. The first configure builds the dependencies again for the new preset (vcpkg restores most from its binary cache). TSan can't map its shadow memory under the high ASLR entropy of recent kernels, including WSL's, so the script runs the tests with ASLR off (`setarch -R`). It exits with 66 on any race. Races in system libraries are suppressed in `tools/tsan.supp`, each with a note saying whose it is.

## The local pipeline

`tools/pipeline.ps1`, run from Windows, does all of the above in order and stops at the first failure: see the README.
