#!/usr/bin/env bash
# Copyright (c) 2026 Henry Frodsham
#
# runs the tests under Valgrind, from a Linux build (see
# documents/LinuxBuild.md). AGENTS.md rule 2: run this on a branch before it
# is merged to production, and rule 4: use it on a change that might leak or
# slow the game down.
#
#   tools/valgrind.sh                  memcheck: leaks and bad memory use
#   tools/valgrind.sh callgrind        where the time goes (open the
#                                      callgrind.out.* with kcachegrind)
#   tools/valgrind.sh massif           how the heap grows (ms_print massif.out.*)
#
# anything after the tool is passed to the tests, e.g. a doctest filter:
#   tools/valgrind.sh memcheck -tc="Wheel*"
#
# BUILD_DIR picks the build to run, build/linux-debug by default. memcheck
# exits non-zero on any error or definite leak, so it can gate a merge. it
# writes memcheck.log in the build; findings that belong to the system's
# libraries are suppressed in tools/valgrind.supp, which says how to add one
set -euo pipefail

here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
build="${BUILD_DIR:-$here/../build/linux-debug}"
tool="${1:-memcheck}"
if [[ $# -gt 0 ]]; then
  shift
fi

if [[ ! -x "$build/tests" ]]; then
  echo "no tests in $build: build them first (cmake --build --preset linux-debug)" >&2
  exit 2
fi
cd "$build"

case "$tool" in
  memcheck)
    exec valgrind --tool=memcheck \
      --leak-check=full \
      --show-leak-kinds=definite,indirect \
      --errors-for-leak-kinds=definite,indirect \
      --track-origins=yes       --keep-debuginfo=yes \
      --error-exitcode=1 \
      --suppressions="$here/valgrind.supp" \
      --log-file=memcheck.log \
      ./tests "$@"
    ;;
  callgrind)
    exec valgrind --tool=callgrind --callgrind-out-file=callgrind.out.%p \
      ./tests "$@"
    ;;
  massif)
    exec valgrind --tool=massif --massif-out-file=massif.out.%p ./tests "$@"
    ;;
  *)
    echo "unknown tool $tool: memcheck, callgrind or massif" >&2
    exit 2
    ;;
esac
