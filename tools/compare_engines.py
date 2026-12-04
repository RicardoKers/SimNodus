# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
"""Runs examples on ngspice and on SimNodus's event engine and compares them (E-14, SN-320).

For each example, the same run goes once through ngspice and once through
the event engine (`sim.run`'s "engine" argument): interactive for a few
simulated seconds at maximum speed, or the project's transient run, with the
scripted inputs of tools/compare_engines.json when the example has any.
Microcontroller edges are exact on both engines unless --edges project, so
the comparison is between the engines and not between averaged and exact
edges. The signals are the project's probes, or up to eight of its named
nets when it has none (or the script's).

For each signal, differences in % of its full scale on ngspice (the largest
of its span and its peak magnitude): the largest and the RMS difference of
evenly spaced points, and the differences of the mean, the minimum and the
maximum; the relative difference of the frequency and the difference of the
duty cycle when both runs measure them. For each run: the engine that ran
(`status.engine`, with the reason of a fallback) and the wall time.

The full scale is the signal's span over all its samples on ngspice, with a
floor of 1 mV (1 uA for a current), so a signal at rest does not turn a few
microvolts into a large percentage. An example the script marks "skip" is
listed with the reason and not run. The summary line
gives, over the example's signals, the worst 95th percentile of the point
differences, the worst mean difference, and the worst duty and frequency
differences. The largest and the RMS point differences are in the JSON only:
on a square wave, a point that falls inside an edge on one engine and
outside it on the other differs by the full step, so they measure where the
points fell rather than the engines (ngspice's edges take a few
microseconds; the event engine's are steps), and the 95th percentile leaves
those few points out.

Run from the repository root:
  python tools/compare_engines.py --build-dir build/release [--examples 10,13] [--json out.json] [--markdown out.md]
"""
import argparse
import glob
import json
import math
import os
import subprocess
import time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
parser.add_argument("--build-dir", default="build/release")
parser.add_argument("--examples", default="all", help="comma-separated example numbers, or all")
parser.add_argument("--seconds", type=float, default=1.0, help="simulated seconds of an interactive run")
parser.add_argument("--points", type=int, default=2000, help="evenly spaced points compared per signal")
parser.add_argument("--edges", choices=["exact", "project"], default="exact",
                    help="microcontroller edges on ngspice: exact (default) or the project's setting")
parser.add_argument("--script", default=os.path.join(ROOT, "tools", "compare_engines.json"),
                    help="scripted inputs, signals and durations per example")
parser.add_argument("--json", help="write the report to this file")
parser.add_argument("--markdown", help="write a table of the report to this file")
options = parser.parse_args()
CLI = os.path.join(ROOT, options.build_dir, "apps", "simnodus", "simnodus-cli")
LIBRARY = os.path.join(ROOT, "resources", "library")


class Serve:
    def __init__(self):
        env = {k: v for k, v in os.environ.items() if k != "SIMNODUS_ANALOG_ENGINE"}
        self.p = subprocess.Popen([CLI, "--library", LIBRARY, "serve"], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE, text=True, encoding="utf-8", env=env)

    def call(self, command, **args):
        self.p.stdin.write(json.dumps({"command": command, "args": args}) + "\n")
        self.p.stdin.flush()
        line = self.p.stdout.readline()
        if not line:
            return {"ok": False, "error": {"code": "crash", "message": "no reply (exit %s)" % self.p.poll()}}
        return json.loads(line)

    def close(self):
        self.p.stdin.close()
        self.p.stderr.read()
        self.p.wait(timeout=60)


def signals_of(inspect):
    out = []
    for p in inspect.get("probes", []):
        at = p["at"]
        if p["kind"] == "current":
            out.append(f"I({at})")
        elif "reference" in p:
            out.append(f"V({at},{p['reference']})")
        else:
            out.append(f"V({at})")
    if not out:
        names = sorted({n["name"] for n in inspect.get("nets", []) if n.get("name") and not n["name"].startswith("N")})
        out = [f"V({n})" for n in names if n not in ("0", "GND")][:8]
    return out


def fallback_reason(messages):
    for m in messages:
        if "Analog engine: ngspice" in m:
            return m
    return ""


def run(path, engine, script):
    s = Serve()
    try:
        r = s.call("project.open", path=path)
        if not r["ok"]:
            return {"error": r["error"]}
        if options.edges == "exact":
            s.call("settings.set", exact_edges=True)
        if script.get("settings"):
            s.call("settings.set", **script["settings"])  # the same on both engines
        inspect = s.call("circuit.inspect")["result"]
        settings = s.call("settings.get")["result"]
        signals = script.get("signals") or signals_of(inspect)
        args = {"signals": signals, "points": options.points, "engine": engine}
        if "from" in script:
            args["from"] = script["from"]  # points and measurements after a start-up, on both engines
        if settings["mode"] != "transient":
            args["duration"] = script.get("seconds", options.seconds)
            if "events" in script:
                args["events"] = script["events"]
        start = time.time()
        r = s.call("sim.run", **args)
        wall = time.time() - start
        if not r["ok"]:
            return {"error": r["error"], "signals": signals}
        result = r["result"]
        messages = result.get("messages", [])
        return {"mode": settings["mode"], "signals": signals, "wall": round(wall, 3),
                "sim_time": result["status"]["time"], "engine": result["status"].get("engine", "?"),
                "fallback": fallback_reason(messages) if engine == "events" else "",
                "values": {x["signal"]: x for x in result["signals"]}}
    finally:
        s.close()


def compare(a, b):
    """Differences of signal b against the reference a."""
    if "error" in a or "error" in b:
        return {"error": a.get("error") or b.get("error")}
    pairs = [(x[1], y[1]) for x, y in zip(a.get("points") or [], b.get("points") or [])
             if x[1] is not None and y[1] is not None]
    if not pairs:
        return None
    # The full scale from every sample (min, max), not only the points: a
    # clock line in bursts can be at rest at every point.
    lo = min([x for x, _ in pairs] + ([a["min"]] if a.get("min") is not None else []))
    hi = max([x for x, _ in pairs] + ([a["max"]] if a.get("max") is not None else []))
    floor = 1e-6 if a.get("unit") == "A" else 1e-3  # a signal at rest: 1 mV or 1 uA
    scale = max(hi - lo, abs(hi), abs(lo), floor)
    diffs = sorted(abs(x - y) for x, y in pairs)

    def pct(key):
        if a.get(key) is None or b.get(key) is None:
            return None
        return round(100 * abs(b[key] - a[key]) / scale, 4)

    out = {"full_scale": scale, "points": len(pairs),
           "max_pct": round(100 * max(diffs) / scale, 4),
           "rms_pct": round(100 * math.sqrt(sum(d * d for d in diffs) / len(diffs)) / scale, 4),
           "p95_pct": round(100 * diffs[min(len(diffs) - 1, int(0.95 * len(diffs)))] / scale, 4),
           "mean_pct": pct("mean"), "min_pct": pct("min"), "max_value_pct": pct("max")}
    fa, fb = a.get("frequency"), b.get("frequency")
    if fa and fb:
        out["frequency_rel_pct"] = round(100 * abs(fb - fa) / fa, 4)
    da, db = a.get("duty"), b.get("duty")
    if da is not None and db is not None:
        out["duty_diff"] = round(abs(db - da), 5)
    return out


wanted = None if options.examples == "all" else {int(x) for x in options.examples.split(",")}
scripts = {}
if os.path.exists(options.script):
    with open(options.script, encoding="utf-8") as f:
        scripts = json.load(f).get("examples", {})
report = []
for path in sorted(glob.glob(os.path.join(ROOT, "examples", "[0-9]*", "[0-9][0-9]_*.snx"))):
    name = os.path.basename(path)[:-4]
    number = int(name[:2])
    if wanted is not None and number not in wanted:
        continue
    script = scripts.get(f"{number:02d}", {})
    if script.get("skip"):
        report.append({"example": name, "skipped": script["skip"]})
        print(f"{name:45} skipped: {script['skip']}", flush=True)
        continue
    ref = run(path, "ngspice", script)
    ev = run(path, "events", script)
    row = {"example": name, "ngspice": {k: v for k, v in ref.items() if k != "values"},
           "events": {k: v for k, v in ev.items() if k != "values"}, "signals": {}}
    if "values" in ref and "values" in ev and ev.get("engine") == "events":
        for sig, a in ref["values"].items():
            if sig in ev["values"]:
                row["signals"][sig] = compare(a, ev["values"][sig])
    found = [c for c in row["signals"].values() if c and "max_pct" in c]
    row["worst_max_pct"] = max((c["max_pct"] for c in found), default=None)
    row["worst_rms_pct"] = max((c["rms_pct"] for c in found), default=None)
    row["worst_p95_pct"] = max((c["p95_pct"] for c in found), default=None)
    row["worst_mean_pct"] = max((c["mean_pct"] or 0 for c in found), default=None)
    row["worst_duty_diff"] = max((c.get("duty_diff", 0) for c in found), default=None)
    row["worst_frequency_rel_pct"] = max((c.get("frequency_rel_pct", 0) for c in found), default=None)
    report.append(row)
    if "error" in ev or "error" in ref:
        used = "error: " + str((ev.get("error") or ref.get("error") or {}).get("message", ""))[:50]
    else:
        used = ev["engine"] + (" (fallback)" if ev.get("fallback") else "")
    walls = f"{ref.get('wall', 0):7.2f}s {ev.get('wall', 0):7.2f}s" if ref.get("wall") and ev.get("wall") else ""
    worst = "-" if row["worst_rms_pct"] is None else (
        f"p95 {row['worst_p95_pct']:.3f} %, mean {row['worst_mean_pct']:.3f} %, "
        f"duty {100 * row['worst_duty_diff']:.2f} pts, freq {row['worst_frequency_rel_pct']:.3f} %")
    print(f"{name:45} {used:20} {walls:17} {worst}", flush=True)

if options.json:
    with open(options.json, "w", encoding="utf-8", newline="\n") as f:
        json.dump({"seconds": options.seconds, "points": options.points, "edges": options.edges, "examples": report},
                  f, indent=1)
        f.write("\n")
if options.markdown:
    lines = ["| Example | Engine | Wall, ngspice | Wall, events | P95 | Mean | Duty (points) | Frequency |",
             "|---|---|---|---|---|---|---|---|"]
    for row in report:
        if "skipped" in row:
            lines.append(f"| {row['example']} | skipped: {row['skipped']} | | | | | | |")
            continue
        ev, ref = row["events"], row["ngspice"]
        engine = ev.get("engine", "error") + (" (fallback)" if ev.get("fallback") else "")
        cell = lambda v: "—" if v is None else f"{v:.3f} %"
        duty = "—" if row["worst_duty_diff"] is None else f"{100 * row['worst_duty_diff']:.2f}"
        lines.append(f"| {row['example']} | {engine} | {ref.get('wall', '—')} s | {ev.get('wall', '—')} s | "
                     f"{cell(row['worst_p95_pct'])} | {cell(row['worst_mean_pct'])} | {duty} | "
                     f"{cell(row['worst_frequency_rel_pct'])} |")
    with open(options.markdown, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
