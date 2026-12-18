#!/usr/bin/env bash
# Copyright (c) 2026 Henry Frodsham
#
# configures and builds one CMake preset on Linux or WSL, without running the
# tests (tools/linux.sh does both): tools/build_linux.sh linux-asan
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
export VCPKG_ROOT="${VCPKG_ROOT:-$HOME/vcpkg}"
cd "$here/.."
cmake --preset "${1:-linux-debug}" > /dev/null
cmake --build --preset "${1:-linux-debug}"
