#!/usr/bin/env python3
# Copyright (c) 2026 Henry Frodsham
"""Starts the game over and over, closing it after a few seconds each time,
to count how often it dies on the way up. No debugger: exit codes only.

  startup_loop.py RUN_DIR [--times 50] [--seconds 4]

Python's standard library only.
"""
import argparse
import os
import subprocess
import sys

parser = argparse.ArgumentParser()
parser.add_argument("run_dir")
parser.add_argument("--times", type=int, default=50)
parser.add_argument("--seconds", type=int, default=4)
args = parser.parse_args()
codes = {}
for n in range(args.times):
    result = subprocess.run(
        [os.path.join(args.run_dir, "application.exe"), "--fuzz", str(n),
         "--fuzz-seconds", str(args.seconds)], cwd=args.run_dir,
        stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=120)
    codes[result.returncode & 0xFFFFFFFF] = codes.get(
        result.returncode & 0xFFFFFFFF, 0) + 1
print({hex(code): count for code, count in codes.items()})
sys.exit(1 if any(codes) else 0)
