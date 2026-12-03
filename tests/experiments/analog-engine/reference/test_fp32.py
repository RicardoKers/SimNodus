# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, json, numpy as np
from scanspice import *
from circuits import *
out = {}
def run(label, cc, g, x0, tol=TIGHT, lms=False, **kw):
    f = solve_scan_lms if lms else solve_scan
    extra = {} if lms else dict(limit=False)
    r64 = f(cc, g, x0, tol=tol, dtype=np.float64, max_it=400, **extra, **kw)
    r32 = f(cc, g, x0, tol=tol, dtype=np.float32, max_it=400, **extra, **kw)
    d = np.max(np.abs(r32.X - r64.X))
    print(f"{label}: FP64 iters {r64.iters} conv {r64.converged} | FP32-scan iters {r32.iters} conv {r32.converged} | max|X32-X64| = {d:.2e}", flush=True)
    out[label] = dict(fp64=r64.iters, fp32=r32.iters, conv32=r32.converged, maxdiff=float(d))
c = rectifier(); cc = c.compile(); g = make_grid(0.1, 5e-6, "trap")
run("rectifier N=20000", cc, g, np.zeros(cc.n))
for sync in (True, False):
    c = buck(sync=sync); cc = c.compile()
    T_end, h = (2e-3 if sync else 0.2e-3), 20e-9
    t = np.arange(int(round(T_end/h))+1)*h
    g = make_grid(T_end, h, "trap", be_at=edge_steps(c.ctrl, t))
    run(f"buck {'sync' if sync else 'diode'} N={g.N}", cc, g, np.zeros(cc.n))
c = ring_oscillator(); cc = c.compile(); x0 = np.zeros(cc.n)
for k in range(5): x0[cc.names.index(f"n{k}")] = 1.8 if k % 2 == 0 else 0.0
x0[cc.names.index("vdd")] = 1.8
g = make_grid(2e-9, 2e-12, "trap")
run("ring 2 ns N=1000", cc, g, x0)
json.dump(out, open("results_fp32.json","w"), indent=1)
