#!/usr/bin/env bash
# Copyright (c) 2026 Henry Frodsham
#
# tools/fuzz_linux.sh over and over, seeds from FROM, alternating the
# presets given, keeping the log of any run that a sanitizer or an exit
# code complains about in sweep_linux/
#
#   tools/fuzz_linux_loop.sh 1000 180 linux-tsan linux-asan
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
seed="${1:-1000}"
seconds="${2:-180}"
shift 2
presets=("$@")
out="${SWEEP_OUT:-$here/../sweep_linux}"
mkdir -p "$out"
n=0
while true; do
  preset="${presets[$((n % ${#presets[@]}))]}"
  log="$out/$preset-$seed.log"
  bash "$here/fuzz_linux.sh" "$preset" "$seed" "$seconds" > "$log" 2>&1
  # the binary is being rebuilt: wait, and play this seed again
  if grep -qE "Text file busy|No such file|^exit 12[67]" "$log"; then
    rm -f "$log"
    sleep 30
    continue
  fi
  if grep -qE "ThreadSanitizer|AddressSanitizer|runtime error|LeakSanitizer|^exit [^0]" "$log"; then
    echo "$preset seed $seed: FINDING" >> "$out/summary.txt"
  else
    echo "$preset seed $seed: clean" >> "$out/summary.txt"
    rm -f "$log"
  fi
  seed=$((seed + 1))
  n=$((n + 1))
done
