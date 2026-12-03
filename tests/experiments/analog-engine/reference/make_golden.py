# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
"""Golden data of experiment E-13 (SN-311): small CSV files that the C++ tests
compare with, so that they never need Python.

Usage (from this folder): python make_golden.py <output dir>

Files (every number with 17 significant digits):
- events_buck_sync_2ms.csv, events_buck_diode_2ms.csv: the event engine's
  states (iL, vC) at every PWM edge, 100 kHz, duty 0.5, 2 ms, from rest
  (pwl_events.solve_sequential_events; the diode is the prototype's PWL
  model: Vf 0.8 V, Ron 0.015 ohm, Goff 1e-9 S);
- events_buck_sync_1s.csv, events_buck_diode_1s.csv: the compiled event
  engine (events_numba.run_events) over 1 s with the duty 0.5 + 0.2 sin(2 pi
  10 t) per period, as bench_events.py; every 500th edge;
- scan_*.csv: trajectory Newton solutions (one row every `stride` steps)
  of the rectifier (TRAP, 5 us, 0.1 s), the synchronous buck (TRAP with BE
  at the edges, 20 ns, 2 ms), the buck with diode (BDF2 + homotopy, 20 ns,
  2 ms) and the CMOS ring (TRAP, 2 ps, 5 ns);
- golden.json: parameters, iteration counts and the files' columns.
"""
import json
import os
import sys

import numpy as np

from circuits import buck, edge_steps, rectifier, ring_oscillator
from events_numba import run_events, tables
from pwl_events import PWLModel, base_intervals, solve_sequential_events
from scanspice import SPICE, TIGHT, make_grid, make_grid_bdf2, solve_homotopy, solve_scan

out_dir = sys.argv[1]
os.makedirs(out_dir, exist_ok=True)
meta = {}


def write(name, header, rows):
    with open(os.path.join(out_dir, name), "w", newline="\n") as f:
        f.write(",".join(header) + "\n")
        for row in rows:
            f.write(",".join(f"{v:.17g}" for v in row) + "\n")
    meta.setdefault("files", {})[name] = header


# --- event engine, 2 ms, duty 0.5 ---------------------------------------------
fsw, T_end = 100e3, 2e-3
for sync in (True, False):
    c = buck(sync=sync)
    cc = c.compile()
    starts, dur, s = base_intervals(c.ctrl, T_end, fsw, 0.5)
    sw = np.stack([s, 1 - s], axis=1) if sync else s
    model = PWLModel(cc, Vf=0.8, Ron_d=0.015)
    Y, nev = solve_sequential_events(model, np.zeros(cc.r), dur, sw)
    t = np.concatenate([starts, [T_end]])
    name = f"events_buck_{'sync' if sync else 'diode'}_2ms.csv"
    write(name, ["t", "iL", "vC"], np.column_stack([t, Y]))
    meta[name] = dict(states=cc.dyn_names, natural_events=int(nev), intervals=int(dur.size))

# --- compiled event engine, 1 s, duty per period ----------------------------------
Tp = 1.0 / fsw
K = int(round(1.0 / Tp))
k = np.arange(K)
d = 0.5 + 0.2 * np.sin(2 * np.pi * 10 * k * Tp)
du = np.empty(2 * K)
swc = np.empty(2 * K, dtype=np.int64)
du[0::2], swc[0::2] = d * Tp, 1
du[1::2], swc[1::2] = (1 - d) * Tp, 0
st = np.concatenate([[0.0], np.cumsum(du)])
for sync in (True, False):
    c = buck(sync=sync)
    cc = c.compile()
    model = PWLModel(cc, Vf=0.8, Ron_d=0.015)
    codes = [(0, 1), (1, 0)] if sync else [(0,), (1,)]
    lam, V, Vi, Vib, cd, dd = tables(model, codes, with_diode=not sync)
    Y, nev, nflow = run_events(lam, V, Vi, Vib, cd, dd, 0.8, 1 / 0.015, np.zeros(cc.r), du, swc, not sync, 48, 40)
    pick = np.arange(0, 2 * K + 1, 500)
    name = f"events_buck_{'sync' if sync else 'diode'}_1s.csv"
    write(name, ["edge", "t", "iL", "vC"], np.column_stack([pick, st[pick], Y[pick]]))
    meta[name] = dict(states=cc.dyn_names, natural_events=int(nev), duty="0.5 + 0.2 sin(2 pi 10 k T) per period k",
                      event_search="48 samples per interval, 40 bisections")

# --- trajectory Newton ------------------------------------------------------------
c = rectifier()
cc = c.compile()
g = make_grid(0.1, 5e-6, "trap")
for label, tol in (("tight", TIGHT), ("spice", SPICE)):
    r = solve_scan(cc, g, np.zeros(cc.n), tol=tol, limit=False)
    meta[f"scan_rectifier_{label}"] = dict(iterations=r.iters, converged=r.converged, N=g.N)
stride = 40
write("scan_rectifier.csv", ["t"] + cc.names, np.column_stack([g.t, r.X[0]])[::stride])
meta["scan_rectifier.csv"] = dict(method="trap, BE first", h=5e-6, tolerance="SPICE", stride=stride)

c = buck(sync=True)
cc = c.compile()
h = 20e-9
t = np.arange(int(round(T_end / h)) + 1) * h
g = make_grid(T_end, h, "trap", be_at=edge_steps(c.ctrl, t))
r = solve_scan(cc, g, np.zeros(cc.n), tol=TIGHT, limit=False)
stride = 250
write("scan_buck_sync.csv", ["t"] + cc.names, np.column_stack([g.t, r.X[0]])[::stride])
meta["scan_buck_sync.csv"] = dict(method="trap, BE first and at the edges", h=h, tolerance="TIGHT", stride=stride,
                                  iterations=r.iters, N=g.N)

c = buck(sync=False)
cc = c.compile()
g = make_grid_bdf2(t=t, be_at=edge_steps(c.ctrl, t))
r = solve_homotopy(cc, g, np.zeros(cc.n), stages=(10.0, 0.1, 1e-3, 1e-6, 0.0), tol=SPICE, max_it=300)
write("scan_buck_diode.csv", ["t"] + cc.names, np.column_stack([g.t, r.X[0]])[::stride])
meta["scan_buck_diode.csv"] = dict(method="BDF2, BE first and at the edges, gshunt homotopy 10/0.1/1e-3/1e-6/0",
                                   h=h, tolerance="SPICE", stride=stride, iterations=r.iters,
                                   per_stage=r.timings["per_stage"], N=g.N)

c = ring_oscillator()
cc = c.compile()
x0 = np.zeros(cc.n)
for i in range(5):
    x0[cc.names.index(f"n{i}")] = 1.8 if i % 2 == 0 else 0.0
x0[cc.names.index("vdd")] = 1.8
g = make_grid(5e-9, 2e-12, "trap")
r = solve_scan(cc, g, x0, tol=SPICE, limit=False, max_it=400)
stride = 5
write("scan_ring.csv", ["t"] + cc.names, np.column_stack([g.t, r.X[0]])[::stride])
meta["scan_ring.csv"] = dict(method="trap, BE first", h=2e-12, tolerance="SPICE", stride=stride,
                             iterations=r.iters, N=g.N)

with open(os.path.join(out_dir, "golden.json"), "w", newline="\n") as f:
    json.dump(meta, f, indent=1)
    f.write("\n")
print(json.dumps({k: v for k, v in meta.items() if k != "files"}, indent=1))
