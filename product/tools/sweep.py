#!/usr/bin/env python3
# Copyright (c) 2026 Henry Frodsham
"""Stability sweep: plays the game at random under the debugger, over and over.

Each run is application.exe --fuzz SEED --fuzz-seconds N (see FuzzInput.h)
under cdb, in a copy of the output folder so the game's config writes stay
out of the real one. A run that crashes, asserts or hangs (the game's own
watchdog breaks into the debugger when a frame takes too long) leaves its
whole log, with every thread's stack, in the findings folder; a clean one
keeps only what the game reported. The same seed plays the same input again.

  sweep.py [--config Debug] [--minutes 60] [--seed 1] [--seconds 300]
           [--out DIR] [--cdb PATH]

Python's standard library only.
"""
import argparse
import os
import re
import shutil
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
CDB = r"C:\Program Files (x86)\Windows Kits\10\Debuggers\x64\cdb.exe"
# run when the debuggee stops: for good (exit) or not. .lastevent says which
COMMANDS = ("sxd av;g;.echo @@STOPPED@@;.lastevent;.echo @@THREADS@@;~*kn 30;"
            ".echo @@FAULT@@;.ecxr;kn 40;!analyze -v;.echo @@END@@;q")


def prepare(config, run_dir):
    source = os.path.join(ROOT, "x64", config)
    if not os.path.isdir(run_dir):
        ignore = shutil.ignore_patterns("tests.*", "*.ilk", "*.log")
        shutil.copytree(source, run_dir, ignore=ignore)
    else:
        # the exe and library may have been rebuilt since
        for name in ("application.exe", "application.pdb"):
            src = os.path.join(source, name)
            for attempt in range(20):
                try:
                    if os.path.exists(src):
                        shutil.copy2(src, run_dir)
                    break
                except OSError:
                    # the last run's process is still letting go of it
                    time.sleep(3)
    custom = os.path.join(run_dir, "config", "custom")
    shutil.rmtree(custom, ignore_errors=True)
    os.makedirs(custom, exist_ok=True)


def forget(path):
    # the game may be a moment longer letting go of the file
    for attempt in range(30):
        try:
            os.remove(path)
            return
        except OSError:
            time.sleep(2)


def verdict(text):
    # the commands are only run, and so only echo alone on a line, when the
    # debuggee stopped short of exiting
    found = re.search(r"^@@STOPPED@@", text, re.MULTILINE)
    if not found:
        return "clean" if "FUZZ: state" in text else "no-stop"
    event = text[found.start():found.start() + 3000]
    if re.search(r"Last event: .*Exit process", event):
        code = re.search(r"Exit process [0-9a-fx:]+, code ([0-9a-fx]+)", event)
        return "clean" if code and int(code.group(1), 16) == 0 else "exit-" + (
            code.group(1) if code else "?")
    return "fault"


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--config", default="Debug")
    parser.add_argument("--minutes", type=float, default=60)
    parser.add_argument("--seed", type=int, default=1)
    parser.add_argument("--seconds", type=int, default=300)
    parser.add_argument("--out", default=os.path.join(ROOT, "sweep"))
    parser.add_argument("--cdb", default=CDB)
    parser.add_argument("--hd", action="store_true",
                        help="the normal heap, not the debug heap a debugger "
                        "brings: how the game runs when nobody is watching")
    args = parser.parse_args()

    run_dir = os.path.join(args.out, "run")
    os.makedirs(args.out, exist_ok=True)
    end = time.time() + args.minutes * 60
    seed = args.seed
    results = []
    while time.time() < end:
        prepare(args.config, run_dir)
        log = os.path.join(args.out, "seed%d.log" % seed)
        command = [args.cdb, "-G"] + (["-hd"] if args.hd else []) + [
                   "-y", run_dir, "-c", COMMANDS,
                   os.path.join(run_dir, "application.exe"), "--fuzz",
                   str(seed), "--fuzz-seconds", str(args.seconds)]
        started = time.time()
        # cdb's console is the game's too, so its output is the log
        hung = False
        out = open(log, "wb")
        proc = subprocess.Popen(command, cwd=run_dir, stdout=out,
                                stderr=subprocess.STDOUT)
        try:
            proc.wait(timeout=args.seconds + 240)
        except subprocess.TimeoutExpired:
            hung = True
            subprocess.run(["taskkill", "/PID", str(proc.pid), "/T", "/F"],
                           stdout=subprocess.DEVNULL)
        out.close()
        try:
            with open(log, encoding="utf-8", errors="replace") as handle:
                text = handle.read()
        except OSError:
            text = ""
        result = "hung" if hung else (verdict(text) if text else "no-log")
        results.append((seed, result))
        print("seed %d: %s (%d s)" % (seed, result, time.time() - started),
              flush=True)
        if result == "clean":
            # what the game said is kept, the debugger's noise isn't
            keep = [line for line in text.splitlines()
                    if re.search(r"FUZZ|WATCHDOG|ERROR|FATAL|WARN", line)
                    and "BGFX" not in line]
            with open(log[:-4] + ".summary", "w", encoding="utf-8") as handle:
                handle.write("\n".join(re.sub(r"\x1b\[[0-9;]*m", "", line)
                                       for line in keep))
            forget(log)
        seed += 1
    bad = [r for r in results if r[1] != "clean"]
    print("%d runs, %d not clean: %s" % (len(results), len(bad), bad))
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
