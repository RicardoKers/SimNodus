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
(`status.engine`, with the reason of a fallback) and the wall time. Both runs
keep up to a million samples per net (`sim.run`'s "history"; the default
100 000 dropped the first quarter second of a one-second run of a motor
driven at 10 kHz on ngspice); a run that still dropped some reports where its
samples start ("history_from") and its signals are not compared.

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

In a script marked "switching", for a signal that switches (span above the
floor), the switching instants and levels as well (E-14 phase 2, G14b.3):
the instants where it crosses the middle of ngspice's span, on both
engines, matched in order, and the largest shift in output steps (the
project's maximum step; the script's "points" set the resolution, which
must be finer than a step); the levels, the medians of the points above and
below that middle, as differences in % of the full scale. Elsewhere they
would mislead: a program's serial data or timing moves its edges, and a
signal that is not two-level has no levels.

A script's "gain" ({"in", "out", "frequency"}) measures an amplifier on
both engines (G14b.4): the components at the frequency and its harmonics
up to the fifth, by a discrete Fourier transform over a whole number of
periods of the compared points; the gain (out over in at the frequency,
negative when inverted), its difference in %, and the distortion of the
output (the harmonics' RMS over the fundamental).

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
        args = {"signals": signals, "points": script.get("points", options.points), "engine": engine,
                "history": 1000000}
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
        out = {"mode": settings["mode"], "signals": signals, "wall": round(wall, 3), "max_step": settings["max_step"],
               "sim_time": result["status"]["time"], "engine": result["status"].get("engine", "?"),
               "fallback": fallback_reason(messages) if engine == "events" else ""}
        dropped = [x["history_from"] for x in result["signals"] if x.get("history_from") is not None]
        if dropped:
            out["history_from"] = max(dropped)  # samples before it were dropped: no comparison
        else:
            out["values"] = {x["signal"]: x for x in result["signals"]}
        return out
    finally:
        s.close()


def crossings(points, level):
    """Instants where the points cross the level (linear between points), with the direction."""
    out = []
    for (t0, v0), (t1, v1) in zip(points, points[1:]):
        if v0 is None or v1 is None:
            continue
        if (v0 < level) != (v1 < level):
            out.append((t0 + (t1 - t0) * (level - v0) / (v1 - v0), 1 if v1 > v0 else -1))
    return out


def tones(points, frequency, harmonics=5):
    """Complex amplitudes at the frequency and its harmonics over a whole number of periods."""
    pts = [(t, v) for t, v in points if v is not None]
    if len(pts) < 2:
        return None
    t0 = pts[0][0]
    periods = math.floor((pts[-1][0] - t0) * frequency + 1e-9)
    if periods < 1:
        return None
    sel = [(t, v) for t, v in pts if t < t0 + periods / frequency - 1e-12]
    mean = sum(v for _, v in sel) / len(sel)
    out = []
    for k in range(1, harmonics + 1):
        w = 2 * math.pi * k * frequency
        re = sum((v - mean) * math.cos(w * t) for t, v in sel)
        im = sum((v - mean) * math.sin(w * t) for t, v in sel)
        out.append(complex(re, -im) * 2 / len(sel))
    return out


def amplifier(a_in, a_out, frequency):
    """Gain at the frequency (negative when inverted) and the output's distortion."""
    ti = tones(a_in.get("points") or [], frequency)
    to = tones(a_out.get("points") or [], frequency)
    if not ti or not to or abs(ti[0]) == 0 or abs(to[0]) == 0:
        return None
    ratio = to[0] / ti[0]
    gain = abs(ratio) * (1 if ratio.real >= 0 else -1)
    thd = math.sqrt(sum(abs(c) ** 2 for c in to[1:])) / abs(to[0])
    return gain, thd


def median(values):
    values = sorted(values)
    return values[len(values) // 2] if values else None


def compare(a, b, step=None, switching=False):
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
    if switching and hi - lo > floor:
        middle = (hi + lo) / 2
        ea = crossings(a.get("points") or [], middle)
        eb = crossings(b.get("points") or [], middle)
        out["edges"] = [len(ea), len(eb)]
        if ea and len(ea) == len(eb) and all(x[1] == y[1] for x, y in zip(ea, eb)):
            shift = max(abs(x[0] - y[0]) for x, y in zip(ea, eb))
            out["edge_shift"] = shift
            if step:
                out["edge_shift_steps"] = round(shift / step, 3)
        for key, above in (("high_pct", True), ("low_pct", False)):
            ma = median([x for x, _ in pairs if (x >= middle) == above])
            mb = median([y for _, y in pairs if (y >= middle) == above])
            if ma is not None and mb is not None:
                out[key] = round(100 * abs(mb - ma) / scale, 4)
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
        switching = bool(script.get("switching"))
        for sig, a in ref["values"].items():
            if sig in ev["values"]:
                row["signals"][sig] = compare(a, ev["values"][sig], ref.get("max_step"), switching)
    if script.get("gain") and "values" in ref and "values" in ev and ev.get("engine") == "events":
        g = script["gain"]
        try:
            a = amplifier(ref["values"][g["in"]], ref["values"][g["out"]], float(g["frequency"]))
            b = amplifier(ev["values"][g["in"]], ev["values"][g["out"]], float(g["frequency"]))
        except KeyError:
            a = b = None
        if a and b:
            row["gain"] = {"ngspice": round(a[0], 5), "events": round(b[0], 5),
                           "diff_pct": round(100 * abs(b[0] - a[0]) / abs(a[0]), 4),
                           "thd_ngspice_pct": round(100 * a[1], 4), "thd_events_pct": round(100 * b[1], 4)}
    found = [c for c in row["signals"].values() if c and "max_pct" in c]
    row["worst_max_pct"] = max((c["max_pct"] for c in found), default=None)
    row["worst_rms_pct"] = max((c["rms_pct"] for c in found), default=None)
    row["worst_p95_pct"] = max((c["p95_pct"] for c in found), default=None)
    row["worst_mean_pct"] = max((c["mean_pct"] or 0 for c in found), default=None)
    row["worst_duty_diff"] = max((c.get("duty_diff", 0) for c in found), default=None)
    row["worst_frequency_rel_pct"] = max((c.get("frequency_rel_pct", 0) for c in found), default=None)
    row["worst_edge_steps"] = max((c["edge_shift_steps"] for c in found if "edge_shift_steps" in c), default=None)
    row["edges_unmatched"] = [s for s, c in row["signals"].items()
                              if c and "edges" in c and "edge_shift" not in c and c["edges"] != [0, 0]]
    row["worst_level_pct"] = max((max(c.get("high_pct", 0), c.get("low_pct", 0)) for c in found
                                  if "high_pct" in c or "low_pct" in c), default=None)
    report.append(row)
    if "error" in ev or "error" in ref:
        used = "error: " + str((ev.get("error") or ref.get("error") or {}).get("message", ""))[:50]
    else:
        used = ev["engine"] + (" (fallback)" if ev.get("fallback") else "")
    walls = f"{ref.get('wall', 0):7.2f}s {ev.get('wall', 0):7.2f}s" if ref.get("wall") and ev.get("wall") else ""
    worst = "-" if row["worst_rms_pct"] is None else (
        f"p95 {row['worst_p95_pct']:.3f} %, mean {row['worst_mean_pct']:.3f} %, "
        f"duty {100 * row['worst_duty_diff']:.2f} pts, freq {row['worst_frequency_rel_pct']:.3f} %")
    if row.get("worst_edge_steps") is not None:
        worst += f", edges {row['worst_edge_steps']:.2f} steps"
    if row.get("edges_unmatched"):
        worst += ", edges unmatched: " + " ".join(row["edges_unmatched"])
    if row.get("worst_level_pct") is not None:
        worst += f", levels {row['worst_level_pct']:.3f} %"
    for engine, r in (("ngspice", ref), ("events", ev)):
        if r.get("history_from") is not None:
            worst = f"not compared: {engine}'s samples start at {r['history_from']:.4g} s (history)"
    if row.get("gain"):
        g = row["gain"]
        worst += (f", gain {g['events']:.4g} against {g['ngspice']:.4g} ({g['diff_pct']:.2f} %), "
                  f"THD {g['thd_events_pct']:.2f} % against {g['thd_ngspice_pct']:.2f} %")
    print(f"{name:45} {used:20} {walls:17} {worst}", flush=True)

if options.json:
    with open(options.json, "w", encoding="utf-8", newline="\n") as f:
        json.dump({"seconds": options.seconds, "points": options.points, "edges": options.edges, "examples": report},
                  f, indent=1)
        f.write("\n")
if options.markdown:
    lines = ["| Example | Engine | Wall, ngspice | Wall, events | P95 | Mean | Duty (points) | Frequency | Edges (steps) "
             "| Levels |",
             "|---|---|---|---|---|---|---|---|---|---|"]
    for row in report:
        if "skipped" in row:
            lines.append(f"| {row['example']} | skipped: {row['skipped']} | | | | | | | | |")
            continue
        ev, ref = row["events"], row["ngspice"]
        engine = ev.get("engine", "error") + (" (fallback)" if ev.get("fallback") else "")
        cell = lambda v: "—" if v is None else f"{v:.3f} %"
        duty = "—" if row["worst_duty_diff"] is None else f"{100 * row['worst_duty_diff']:.2f}"
        lines.append(f"| {row['example']} | {engine} | {ref.get('wall', '—')} s | {ev.get('wall', '—')} s | "
                     f"{cell(row['worst_p95_pct'])} | {cell(row['worst_mean_pct'])} | {duty} | "
                     f"{cell(row['worst_frequency_rel_pct'])} | "
                     f"{'—' if row.get('worst_edge_steps') is None else format(row['worst_edge_steps'], '.2f')}"
                     f"{' (unmatched)' if row.get('edges_unmatched') else ''} | {cell(row.get('worst_level_pct'))} |")
    with open(options.markdown, "w", encoding="utf-8", newline="\n") as f:
        f.write("\n".join(lines) + "\n")
