#!/usr/bin/env bash
# Copyright (c) 2026 Henry Frodsham
#
# the stability sweep (--fuzz) on Linux, with no screen: SDL's offscreen
# driver, from a sanitizer build (tools/build_linux.sh linux-tsan or
# linux-asan, or plain linux-debug), reporting what the sanitizer finds
#
#   tools/fuzz_linux.sh linux-tsan 7 120     preset, seed, seconds
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
preset="${1:-linux-asan}"
seed="${2:-1}"
seconds="${3:-120}"
cd "$here/../build/$preset"
export SDL_VIDEODRIVER=offscreen
export ASAN_OPTIONS="detect_leaks=0:halt_on_error=1:abort_on_error=0"
export UBSAN_OPTIONS="print_stacktrace=1:suppressions=$here/ubsan.supp"
export TSAN_OPTIONS="suppressions=$here/tsan.supp halt_on_error=0 second_deadlock_stack=1"
runner=()
if [[ "$preset" == *tsan* ]]; then runner=(setarch "$(uname -m)" -R); fi
timeout $((seconds + 240)) "${runner[@]}" ./application --fuzz "$seed" \
  --fuzz-seconds "$seconds" 2>&1 | grep -v "BGFX\|INFO 20"
echo "exit ${PIPESTATUS[0]}"
