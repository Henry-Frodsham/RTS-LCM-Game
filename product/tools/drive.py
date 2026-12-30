#!/usr/bin/env python3
# Copyright (c) 2026 Henry Frodsham
"""Plays and measures the running game from outside it (DriveRunner.h).

The game is started with --drive DIR, in a window that is never shown, and
takes JSON commands from DIR/commands.jsonl. Input goes in as SDL events, not
through the desktop, so this is safe to run while someone is using the
machine. docs/Driving.md lists every command.

  drive.py start [--config Release] [--dir DIR]   launch the game, wait for it
  drive.py stop                                   quit it
  drive.py CMD [key=value ...]                    send one command, print the answer
      drive.py ui filter=Buildings                what is on screen
      drive.py click element=CityBuildingsButton
      drive.py key key=Escape
      drive.py measure frames=300 label=idle      frame and tick times, zones
  drive.py script FILE.json                       a JSON list of commands, in order
  drive.py bench FILE.json [--config Release]     start, run the script, stop, and
                                                  print each measure as a table

values are read as JSON where they parse (frames=300, from=[1,2]), else as text.
Python's standard library only.
"""
import argparse
import json
import os
import shutil
import subprocess
import sys
import time

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))


class Game:
    def __init__(self, run_dir):
        self.run_dir = run_dir
        self.drive_dir = os.path.join(run_dir, "drive")
        self.commands = os.path.join(self.drive_dir, "commands.jsonl")
        self.results = os.path.join(self.drive_dir, "results.jsonl")
        self.pid_file = os.path.join(run_dir, "game.pid")
        self.seen = 0

    def start(self, config, extra=()):
        source = os.path.join(ROOT, "x64", config)
        if os.path.exists(self.pid_file):
            self.stop()
        # a copy, so the game's config writes stay out of the real folder
        shutil.rmtree(self.run_dir, ignore_errors=True)
        shutil.copytree(source, self.run_dir,
                        ignore=shutil.ignore_patterns("tests.*", "*.ilk", "*.log", "*.json.watching"))
        custom = os.path.join(self.run_dir, "config", "custom")
        shutil.rmtree(custom, ignore_errors=True)
        os.makedirs(custom, exist_ok=True)
        os.makedirs(self.drive_dir, exist_ok=True)
        log = open(os.path.join(self.run_dir, "game.log"), "w")
        proc = subprocess.Popen(
            [os.path.join(self.run_dir, "application.exe"), "--drive", self.drive_dir, *extra],
            cwd=self.run_dir, stdout=log, stderr=subprocess.STDOUT)
        with open(self.pid_file, "w") as handle:
            handle.write(str(proc.pid))
        deadline = time.time() + 60
        while time.time() < deadline:
            if proc.poll() is not None:
                sys.exit("the game exited at once (code %s); see %s/game.log" % (proc.returncode, self.run_dir))
            if os.path.exists(self.results) and os.path.getsize(self.results) > 0:
                self.seen = 1
                return proc.pid
            time.sleep(0.2)
        sys.exit("the game didn't answer in 60 s")

    def attach(self):
        if not os.path.exists(self.pid_file):
            sys.exit("no game is running: drive.py start")
        with open(self.results) as handle:
            self.seen = sum(1 for _ in handle)

    def send(self, command, timeout=300):
        command = dict(command)
        command["id"] = time.time_ns()
        with open(self.commands, "a") as handle:
            handle.write(json.dumps(command) + "\n")
        deadline = time.time() + timeout
        while time.time() < deadline:
            with open(self.results) as handle:
                lines = handle.read().splitlines()
            for line in lines[self.seen:]:
                try:
                    answer = json.loads(line)
                except ValueError:
                    continue
                if answer.get("id") == command["id"]:
                    self.seen = lines.index(line) + 1
                    return answer
            time.sleep(0.02)
        return {"ok": False, "error": "no answer in %d s" % timeout}

    def stop(self):
        if not os.path.exists(self.pid_file):
            return
        with open(self.pid_file) as handle:
            pid = int(handle.read())
        try:
            with open(self.commands, "a") as out:
                out.write(json.dumps({"cmd": "quit"}) + "\n")
            for _ in range(100):
                if not alive(pid):
                    break
                time.sleep(0.1)
        except OSError:
            pass
        if alive(pid):
            subprocess.run(["taskkill", "/PID", str(pid), "/F"], capture_output=True)
        try:
            os.remove(self.pid_file)
        except OSError:
            pass


def alive(pid):
    if os.name == "nt":
        out = subprocess.run(["tasklist", "/FI", "PID eq %d" % pid], capture_output=True, text=True).stdout
        return str(pid) in out
    try:
        os.kill(pid, 0)
        return True
    except OSError:
        return False


def parse_pairs(pairs):
    out = {}
    for pair in pairs:
        key, _, value = pair.partition("=")
        try:
            out[key] = json.loads(value)
        except ValueError:
            out[key] = value
    return out


def table(answer):
    """a measure's answer, as the few lines a person reads"""
    lines = ["%s: %d frames in %.1f s, %.0f fps, %d ticks, memory %s MB" % (
        answer.get("label") or "measure", answer["frames"], answer["seconds"], answer["fps"],
        answer["ticks"], answer["memory_mb"])]
    keys = ["frame_ms", "render_ms", "ui_update_ms", "ui_render_ms", "ui_draws", "tick_ms"]
    if answer.get("gpu_frames"):
        keys += ["gpu_ms", "gpu_scene_ms", "gpu_ui_ms"]
    else:
        lines.append("  no GPU times: this graphics card or driver gives none")
    for key in keys:
        stats = answer[key]
        lines.append("  %-14s mean %7.3f  p50 %7.3f  p95 %7.3f  p99 %7.3f  max %8.3f" % (
            key, stats["mean"], stats["p50"], stats["p95"], stats["p99"], stats["max"]))
    lines.append("  %-34s %10s %10s %9s %9s" % ("zone", "ms/frame", "ms/call", "calls", "max ms"))
    for zone in answer["zones"]:
        lines.append("  %-34s %10.4f %10.4f %9d %9.3f" % (
            zone["zone"], zone["ms_per_frame"], zone["ms_per_call"], zone["calls"], zone["ms_max"]))
    return "\n".join(lines)


def expand(commands, folder):
    """{"cmd": "include", "file": F} stands for the commands in F, found beside the script"""
    out = []
    for command in commands:
        if command.get("cmd") == "include":
            path = os.path.join(folder, command["file"])
            with open(path) as handle:
                out.extend(expand(json.load(handle), os.path.dirname(path)))
        else:
            out.append(command)
    return out


def run_script(game, commands, quiet=False):
    results = []
    for command in commands:
        answer = game.send(command, command.get("timeout", 300) + 30 if isinstance(command, dict) else 300)
        results.append(answer)
        if quiet and answer.get("ok") and command["cmd"] == "measure":
            print(table(answer))
        elif not quiet or not answer.get("ok"):
            print(json.dumps(answer))
        if not answer.get("ok") and not command.get("optional"):
            print("stopped: %s failed" % command["cmd"], file=sys.stderr)
            break
    return results


def main():
    parser = argparse.ArgumentParser(add_help=False)
    parser.add_argument("--dir", default=os.path.join(ROOT, "drive_run"))
    parser.add_argument("--config", default="Release")
    parser.add_argument("--max-fps", help="start the game with --max-fps N")
    parser.add_argument("--json", action="store_true", help="print a measure as JSON")
    options, rest = parser.parse_known_args()
    if not rest or rest[0] in ("-h", "--help"):
        print(__doc__)
        return 0
    game = Game(options.dir)
    verb, args = rest[0], rest[1:]
    if verb == "start":
        print("started, pid", game.start(options.config, ["--max-fps", options.max_fps] if options.max_fps else []))
    elif verb == "stop":
        game.stop()
    elif verb == "script":
        game.attach()
        with open(args[0]) as handle:
            run_script(game, expand(json.load(handle), os.path.dirname(os.path.abspath(args[0]))))
    elif verb == "bench":
        with open(args[0]) as handle:
            commands = expand(json.load(handle), os.path.dirname(os.path.abspath(args[0])))
        game.start(options.config, ["--max-fps", options.max_fps] if options.max_fps else [])
        try:
            run_script(game, commands, quiet=not options.json)
        finally:
            game.stop()
    else:
        game.attach()
        command = {"cmd": verb}
        command.update(parse_pairs(args))
        answer = game.send(command, command.get("timeout", 300) + 30)
        if answer.get("ok") and verb == "measure" and not options.json:
            print(table(answer))
        elif answer.get("ok") and verb == "ui":
            for each in answer["elements"]:
                print("%-34s %-5s %-22s %s" % (each["name"], each["kind"], each["box"], each["label"]))
        else:
            print(json.dumps(answer))
    return 0


if __name__ == "__main__":
    sys.exit(main())
