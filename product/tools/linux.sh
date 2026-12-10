#!/usr/bin/env bash
# Copyright (c) 2026 Henry Frodsham
#
# configures, builds and tests one CMake preset on Linux or WSL. the Linux
# half of tools/pipeline.ps1, and usable on its own:
#
#   tools/linux.sh                 linux-debug
#   tools/linux.sh linux-tsan      the tests under ThreadSanitizer
#
# anything after the preset is passed to the tests, e.g. -tc="Lockstep*".
# VCPKG_ROOT defaults to ~/vcpkg
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
root="$here/.."
preset="${1:-linux-debug}"
if [[ $# -gt 0 ]]; then
  shift
fi
export VCPKG_ROOT="${VCPKG_ROOT:-$HOME/vcpkg}"

cd "$root"
cmake --preset "$preset" > /dev/null
cmake --build --preset "$preset"

cd "build/$preset"
if [[ "$preset" == *tsan* ]]; then
  # TSan can't map its shadow memory under the high ASLR entropy of newer
  # kernels, so the tests run with ASLR off. exitcode 66 on any race
  export TSAN_OPTIONS="suppressions=$here/tsan.supp halt_on_error=0 exitcode=66 ${TSAN_OPTIONS:-}"
  exec setarch "$(uname -m)" -R ./tests "$@"
fi
exec ./tests "$@"
