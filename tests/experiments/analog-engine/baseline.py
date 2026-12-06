# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
"""E-13 speed baseline (SN-311) and the speed runs of gate G13b.4.

Runs examples through simnodus-cli at maximum speed (speed 0) for 2 s of
simulated time, three times each, and reports the median and the spread of
the ratio of simulated to wall-clock time. Configurations:

- averaged: exact microcontroller edges off (ADR 0091);
- exact: exact microcontroller edges on (ADR 0093);
- board: the example's board alone, every other part deleted: the ceiling of
  the emulator and the session with no circuit to solve.

With --script (E-14 phase 3, G14c.2), an example that tools/compare_engines.json
scripts runs its scripted inputs ("events") for its "seconds", so the speed
is that of the run the comparison measures (motors turning, loads changing)
and not of the example at rest.

The analog engine is whatever the environment selects
(SIMNODUS_ANALOG_ENGINE); run it once without and once with the variable.

Run from the repository root:
  python tests/experiments/analog-engine/baseline.py --build-dir build/dev --json out.json
"""
import argparse
import glob
import json
import os
import statistics
import subprocess
import time

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__)))))
parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
parser.add_argument("--build-dir", default="build/dev")
parser.add_argument("--examples", default="02,05,06,10,13,14")
parser.add_argument("--configs", default="averaged,exact,board")
parser.add_argument("--seconds", type=float, default=2.0)
parser.add_argument("--repeat", type=int, default=3)
parser.add_argument("--json")
parser.add_argument("--script", nargs="?", const=os.path.join(ROOT, "tools", "compare_engines.json"),
                    help="run the scripted inputs of this file (default tools/compare_engines.json)")
options = parser.parse_args()
SCRIPTS = {}
if options.script:
    with open(options.script, encoding="utf-8") as f:
        SCRIPTS = json.load(f).get("examples", {})
CLI = os.path.join(ROOT, options.build_dir, "apps", "simnodus", "simnodus-cli")


class Serve:
    def __init__(self):
        self.p = subprocess.Popen([CLI, "--library", os.path.join(ROOT, "resources", "library"), "serve"],
                                  stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True,
                                  encoding="utf-8")

    def call(self, command, **args):
        self.p.stdin.write(json.dumps({"command": command, "args": args}) + "\n")
        self.p.stdin.flush()
        line = self.p.stdout.readline()
        if not line:
            return {"ok": False, "error": {"code": "crash", "message": "no reply (exit %s)" % self.p.poll()}}
        return json.loads(line)

    def close(self):
        self.p.stdin.close()
        err = self.p.stderr.read()
        self.p.wait(timeout=60)
        return err


def find(number):
    hits = glob.glob(os.path.join(ROOT, "examples", "[0-9]*", f"{number}_*.snx"))
    return hits[0]


def run_once(path, config, number):
    script = SCRIPTS.get(number, {})
    s = Serve()
    row = {}
    try:
        r = s.call("project.open", path=path)
        if not r["ok"]:
            return {"error": r["error"]}
        mode = s.call("settings.get")["result"]["mode"]
        if config == "board":
            inspect = s.call("circuit.inspect")["result"]
            keep = [c["designator"] for c in inspect["components"]
                    if "firmware" in c.get("parameters", {}) or c["type"] == "ground"]
            others = [c["designator"] for c in inspect["components"] if c["designator"] not in keep]
            if others:
                s.call("items.delete", items=others)
        s.call("settings.set", exact_edges=(config == "exact"), speed="0")
        args = {"duration": str(script.get("seconds", options.seconds))} if mode == "interactive" else {}
        if script.get("events") and config != "board":
            args["events"] = script["events"]
        start = time.perf_counter()
        r = s.call("sim.run", **args)
        wall = time.perf_counter() - start
        if not r["ok"]:
            return {"error": r["error"]}
        st = r["result"]["status"]
        row = dict(mode=mode, sim_time=st["time"], wall=wall, ratio=st["time"] / wall,
                   reported=st.get("real_time_factor"), messages=r["result"].get("messages", []))
    finally:
        row["stderr"] = [line for line in s.close().splitlines() if line.strip()][:5]
    return row


results = []
for number in options.examples.split(","):
    path = find(number)
    for config in options.configs.split(","):
        runs = [run_once(path, config, number) for _ in range(options.repeat)]
        ok = [r for r in runs if "ratio" in r]
        ratios = sorted(r["ratio"] for r in ok)
        entry = dict(example=os.path.basename(path)[:-4], config=config, runs=runs,
                     median=statistics.median(ratios) if ratios else None,
                     spread=(ratios[-1] - ratios[0]) if ratios else None)
        results.append(entry)
        if ratios:
            print(f"{entry['example'][:40]:40} {config:9} {entry['median']:7.2f}x  "
                  f"(min {ratios[0]:.2f}, max {ratios[-1]:.2f}; mode {ok[0]['mode']})", flush=True)
        else:
            print(f"{entry['example'][:40]:40} {config:9} failed: {runs[0].get('error')}", flush=True)

if options.json:
    with open(options.json, "w", encoding="utf-8", newline="\n") as f:
        json.dump(dict(engine=os.environ.get("SIMNODUS_ANALOG_ENGINE", "ngspice"), seconds=options.seconds,
                       script=os.path.relpath(options.script, ROOT).replace(os.sep, "/") if options.script else None,
                       results=results), f, indent=1)
        f.write("\n")
