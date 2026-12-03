# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, json, subprocess, os, numpy as np
from scanspice import *
from circuits import *
from seq_numba import solve_sequential_numba
out = {}
def tbest(fn, rep=3):
    best = 1e9; res = None
    for _ in range(rep):
        t0 = time.perf_counter(); res = fn(); best = min(best, time.perf_counter()-t0)
    return best, res

# ---------- cases
cases = {}
c = rectifier(); cc = c.compile(); g = make_grid(0.1, 5e-6, "trap")
cases["rectifier"] = (c, cc, g, np.zeros(cc.n))
for sync in (False, True):
    c = buck(sync=sync); cc = c.compile(); T_end, h = 2e-3, 20e-9
    t = np.arange(int(round(T_end/h))+1)*h
    g = make_grid(T_end, h, "trap", be_at=edge_steps(c.ctrl, t))
    cases["buck_sync" if sync else "buck_diode"] = (c, cc, g, np.zeros(cc.n))
c = ring_oscillator(); cc = c.compile(); x0 = np.zeros(cc.n)
for k in range(5): x0[cc.names.index(f"n{k}")] = 1.8 if k % 2 == 0 else 0.0
x0[cc.names.index("vdd")] = 1.8
cases["ring"] = (c, cc, make_grid(5e-9, 2e-12, "trap"), x0)

# warm up numba
c0, cc0, g0, x00 = cases["rectifier"]; solve_sequential_numba(cc0, make_grid(1e-3, 5e-6, "trap"), x00)
cr, ccr, gr, xr = cases["ring"]; solve_sequential_numba(ccr, make_grid(1e-10, 2e-12, "trap"), xr)

for name, (c, cc, g, x0) in cases.items():
    tn, (Xn, itn) = tbest(lambda: solve_sequential_numba(cc, g, x0, tol=SPICE))
    out[name] = dict(N=g.N, n=cc.n, r=cc.r, numba_s=tn, numba_newton=int(itn), numba_us_per_step=tn/g.N*1e6)
    print(f"{name}: N={g.N} n={cc.n} r={cc.r} | numba seq {tn:.3f}s ({tn/g.N*1e6:.2f} us/step, {itn/g.N:.2f} it/step)", flush=True)
json.dump(out, open("results_numba.json","w"), indent=1)
