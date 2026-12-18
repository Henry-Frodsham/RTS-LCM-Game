#!/usr/bin/env python3
# Copyright (c) 2026 Henry Frodsham
"""Watches the game's state (StateDump.h).

The game writes its state only while this is open: this touches
FILE.watching every moment it runs, and the game stops writing once that is
older than StateWatch::kWatcherGone (5 s). FILE is state.json in the game's
working folder, or what the game's --watch gave.

  watch_state.py [FILE]          prints a line for each change worth knowing
                                 (one line an event, so a log or a monitor
                                 can follow it), and when the game stalls
  watch_state.py [FILE] --once   prints the whole state, summarised, and exits
  watch_state.py [FILE] --json   prints the raw JSON and exits
  watch_state.py [FILE] --ui     the same three, for the UI (UiDump.h) in
                                 FILE's .ui.json beside it: what shows, what
                                 RmlUi drew against the model's word, and the
                                 last things the UI was told to do

Python's standard library only.
"""
import argparse
import json
import os
import re
import sys
import time

WHOLE_SHARE = 10000  # kWholeShare, CityPopulation.h


class Heartbeat:
    """FILE.watching, touched by beat() and removed once done with"""

    def __init__(self, path):
        self.path = path + ".watching"

    def beat(self):
        try:
            with open(self.path, "a", encoding="utf-8"):
                pass
            os.utime(self.path)
        except OSError:
            pass  # tried again next beat

    def __enter__(self):
        self.beat()
        return self

    def __exit__(self, *_):
        try:
            os.remove(self.path)
        except OSError:
            pass


def load(path):
    """the state in path, or None while there is none or it is mid write"""
    try:
        with open(path, encoding="utf-8") as file:
            return json.load(file)
    except (OSError, ValueError):
        return None


def met_percent(city):
    met, heads = city.get("met", {}), city.get("heads", {})
    total = sum(heads.values())
    if not total:
        return 100
    return round(sum(met.get(c, WHOLE_SHARE) * n for c, n in heads.items())
                 * 100 / (WHOLE_SHARE * total))


def problems(city):
    return sorted(f"{p['kind']}" + (f" {p['good']}" if p.get("good") else "")
                  for p in city.get("problems", []))


def units_by_owner(state):
    owners = {}
    for unit in state["units"]:
        each = owners.setdefault(unit.get("owner", "-"),
                                 {"units": 0, "fighting": 0, "moving": 0})
        each["units"] += 1
        each["fighting"] += unit.get("in_combat", False)
        each["moving"] += unit.get("path_left", 0) > 0
    return owners


def summary(state):
    lines = [f"tick {state['tick']} ({state['seconds']:.1f} s)  "
             f"hash {state['hash']}  cities {state['counts']['cities']}  "
             f"units {state['counts']['units']}  "
             f"caravans {state['counts']['caravans']}"]
    if state["money"]:
        lines.append("money: " + "  ".join(
            f"P{p} {m}" for p, m in state["money"].items()))
    for city in state["cities"]:
        stock = " ".join(f"{g} {n}" for g, n in city.get("stock", {}).items()
                         if n)
        built = ", ".join(f"{b['name']} {b['level']}"
                          for b in city.get("buildings", []))
        lines.append(
            f"city {city.get('name', '?')} [#{city['id']}, "
            f"P{city.get('owner', '-')}] pop {city.get('population', 0)}"
            f"/{city.get('capacity', '-')}  needs met {met_percent(city)}%  "
            f"earns {city.get('earned_per_minute', 0) / 100:.2f}/min")
        if stock:
            lines.append(f"  stock: {stock}")
        if built:
            lines.append(f"  built: {built}")
        if city.get("project"):
            p = city["project"]
            lines.append(f"  project: {p['name']} {p['done']}/{p['needed']}")
        if problems(city):
            lines.append("  problems: " + ", ".join(problems(city)))
    for owner, each in units_by_owner(state).items():
        lines.append(f"units P{owner}: {each['units']}  "
                     f"fighting {each['fighting']}  moving {each['moving']}")
    for caravan in state["caravans"]:
        lines.append(f"caravan #{caravan['id']} from #{caravan['home']} "
                     f"{caravan['leg']}  {caravan.get('good', '')} "
                     f"x{caravan['cargo']}  purse {caravan['purse']}")
    return "\n".join(lines)


def changes(old, new):
    """one line for each change between two states worth telling"""
    stamp = f"[{new['seconds']:.0f}s]"
    out = []
    if new["tick"] < old["tick"]:
        out.append(f"{stamp} the game restarted (tick {new['tick']})")
    for player, money in new["money"].items():
        before = old["money"].get(player)
        if before != money:
            out.append(f"{stamp} P{player} money {before} -> {money}")
    old_cities = {c["id"]: c for c in old["cities"]}
    new_cities = {c["id"]: c for c in new["cities"]}
    for cid, city in new_cities.items():
        name = city.get("name", f"#{cid}")
        was = old_cities.get(cid)
        if was is None:
            out.append(f"{stamp} city {name} founded by "
                       f"P{city.get('owner', '-')}")
            continue
        if was.get("owner") != city.get("owner"):
            out.append(f"{stamp} city {name} now P{city.get('owner', '-')}")
        if was.get("population") != city.get("population"):
            out.append(f"{stamp} city {name} pop {was.get('population')} -> "
                       f"{city.get('population')}")
        levels = {b["name"]: b["level"] for b in city.get("buildings", [])}
        was_levels = {b["name"]: b["level"] for b in was.get("buildings", [])}
        for building, level in levels.items():
            if was_levels.get(building, 0) != level:
                out.append(f"{stamp} city {name} {building} level "
                           f"{was_levels.get(building, 0)} -> {level}")
        if problems(was) != problems(city):
            out.append(f"{stamp} city {name} problems: "
                       + (", ".join(problems(city)) or "none"))
    for cid, city in old_cities.items():
        if cid not in new_cities:
            out.append(f"{stamp} city {city.get('name', cid)} is gone")
    old_units, new_units = units_by_owner(old), units_by_owner(new)
    for owner in sorted(set(old_units) | set(new_units), key=str):
        before = old_units.get(owner, {"units": 0, "fighting": 0})
        after = new_units.get(owner, {"units": 0, "fighting": 0})
        if before["units"] != after["units"]:
            out.append(f"{stamp} P{owner} units {before['units']} -> "
                       f"{after['units']}")
        if bool(before["fighting"]) != bool(after["fighting"]):
            out.append(f"{stamp} P{owner} " + (
                f"in combat ({after['fighting']} units)"
                if after["fighting"] else "out of combat"))
    if old["counts"]["caravans"] != new["counts"]["caravans"]:
        out.append(f"{stamp} caravans {old['counts']['caravans']} -> "
                   f"{new['counts']['caravans']}")
    return out


def ui_path(path):
    return os.path.splitext(path)[0] + ".ui.json"


def ui_summary(ui):
    """the UI's frame, what shows in each overlay, whatever RmlUi and the
    model disagree on, and the trail"""
    lines = [f"frame {ui['frame']}"]
    for overlay in ui["overlays"]:
        if "pinned" in overlay:
            lines.append(f"{overlay['name']}: {overlay['pinned']} pinned")
            continue
        shown = [e for e in overlay["elements"] if e["model"]["shows"]]
        lines.append(f"{overlay['name']}: {len(shown)} shown"
                     + ("" if overlay["visible"] else " (overlay hidden)"))
    for name in diverged(ui):
        lines.append(f"DIVERGED {name}")
    lines.append("trail:")
    lines.extend(f"  [{n['frame']}] {n['what']}" for n in ui["trail"][-30:])
    return "\n".join(lines)


def diverged(ui):
    return sorted(e["name"] for o in ui["overlays"]
                  for e in o.get("elements", []) if e["diverged"])


def watch_ui(path, heart, poll, ignore):
    """a line for each element that starts or stops diverging, and for each
    event the UI is told of, as it comes"""
    seen, split = set(), set()
    print(f"watching {path}", flush=True)
    while True:
        heart.beat()
        ui = load(path)
        if ui is not None:
            for note in ui["trail"]:
                key = (note["frame"], note["what"])
                if key not in seen:
                    seen.add(key)
                    if ignore and re.search(ignore, note["what"]):
                        continue
                    print(f"[{note['frame']}] {note['what']}", flush=True)
            now = set(diverged(ui))
            for name in sorted(now - split):
                print(f"[{ui['frame']}] DIVERGED {name}", flush=True)
            for name in sorted(split - now):
                print(f"[{ui['frame']}] agrees again {name}", flush=True)
            split = now
        time.sleep(poll)


def fresh_state(path, heart, wait, poll):
    """the first state the game writes after this asks for one, or None if
    none comes within wait seconds"""
    asked = time.time()
    while time.time() - asked < wait:
        heart.beat()
        try:
            written = os.path.getmtime(path)
        except OSError:
            written = 0
        state = load(path) if written >= asked else None
        if state is not None:
            return state
        time.sleep(poll)
    return None


def watch(path, heart, poll, stall):
    last, last_change, stalled = None, time.monotonic(), False
    print(f"watching {path}", flush=True)
    while True:
        heart.beat()
        state = load(path)
        if state is not None and (last is None or
                                  state["tick"] != last["tick"]):
            if last is None:
                print(summary(state), flush=True)
            else:
                for line in changes(last, state):
                    print(line, flush=True)
            if stalled:
                print(f"[{state['seconds']:.0f}s] the game is running again",
                      flush=True)
            last, last_change, stalled = state, time.monotonic(), False
        elif not stalled and time.monotonic() - last_change > stall:
            stalled = True
            print("no new state for {:.0f} s: the game is paused, in a menu, "
                  "closed, or writing somewhere else".format(stall),
                  flush=True)
        time.sleep(poll)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("file", nargs="?", default="state.json",
                        help="the game's state file (state.json)")
    parser.add_argument("--once", action="store_true",
                        help="print the state, summarised, and exit")
    parser.add_argument("--json", action="store_true",
                        help="print the raw state and exit")
    parser.add_argument("--ui", action="store_true",
                        help="the UI's state (FILE's .ui.json) instead")
    parser.add_argument("--ignore", default="FPS",
                        help="with --ui, a regex for trail events not worth "
                             "printing: the frame counter's text changes "
                             "every frame (FPS)")
    parser.add_argument("--poll", type=float, default=0.5,
                        help="seconds between reads (0.5)")
    parser.add_argument("--stall", type=float, default=5.0,
                        help="seconds without a new state before saying so")
    parser.add_argument("--wait", type=float, default=5.0,
                        help="with --once or --json, seconds to wait for "
                             "the game to write (5)")
    args = parser.parse_args()
    # captions hold characters a Windows console's code page lacks
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    path = ui_path(args.file) if args.ui else args.file
    with Heartbeat(args.file) as heart:
        if args.once or args.json:
            state = fresh_state(path, heart, args.wait, args.poll)
            if state is None:
                print(f"the game wrote no state to "
                      f"{os.path.abspath(path)} in {args.wait:.0f} s: "
                      "is it running, and past the menu?", file=sys.stderr)
                return 1
            print(json.dumps(state, indent=1) if args.json
                  else ui_summary(state) if args.ui else summary(state))
            return 0
        try:
            if args.ui:
                watch_ui(path, heart, args.poll, args.ignore)
            else:
                watch(path, heart, args.poll, args.stall)
        except KeyboardInterrupt:
            pass
    return 0


if __name__ == "__main__":
    sys.exit(main())
