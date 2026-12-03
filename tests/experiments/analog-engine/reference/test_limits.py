# Copyright (c) 2026 Ricardo Kerschbaumer
# SPDX-License-Identifier: MIT
import time, json, numpy as np
from scanspice import *
from circuits import *
out = {}
# 5-stage CMOS ring oscillator (lambda_max ~ 0)
c = ring_oscillator(); cc = c.compile()
names = cc.names
x0 = np.zeros(cc.n)
VDD = 1.8
for k in range(5):
    x0[names.index(f"n{k}")] = VDD if k % 2 == 0 else 0.0
x0[names.index("vdd")] = VDD
h = 2e-12
for T_end in (1e-9, 2e-9, 5e-9, 10e-9, 20e-9):
    g = make_grid(T_end, h, "trap")
    t0 = time.time(); r = solve_scan(cc, g, x0, tol=SPICE, limit=False, max_it=400); t1 = time.time()
    msg = f"ring T={T_end*1e9:.0f}ns N={g.N}: iters {r.iters} conv {r.converged} {t1-t0:.1f}s"
    if T_end <= 5e-9:
        Xs, its = solve_sequential(cc, g, x0, tol=SPICE)
        msg += f" | err {np.max(np.abs(r.X[0]-Xs)):.1e} V | seq {its.sum()} ({its.mean():.2f}/step)"
        if T_end == 5e-9:
            v = Xs[:, names.index("n0")]
            cr = np.nonzero((v[:-1] < 0.9) & (v[1:] >= 0.9))[0]
            out["ring_period_ns"] = float(np.diff(g.t[cr]).mean()*1e9) if cr.size > 1 else None
            msg += f" period ~{out['ring_period_ns']:.3f} ns"
    print(msg, flush=True)
    out[f"ring_{T_end*1e9:.0f}ns"] = dict(N=g.N, iters=r.iters, conv=r.converged)
# Chua (chaotic)
c = chua(); cc = c.compile()
x0 = np.zeros(cc.n); x0[cc.names.index("v1")] = 0.1
h = 1e-6
for T_end in (0.5e-3, 1e-3, 2e-3, 5e-3, 10e-3, 20e-3):
    g = make_grid(T_end, h, "trap")
    t0 = time.time()
    try:
        with np.errstate(all="ignore"):
            r = solve_scan(cc, g, x0, tol=SPICE, limit=False, max_it=600)
    except FloatingPointError as e:
        print(f"chua T={T_end*1e3:.1f}ms N={g.N}: DIVERGED ({e})", flush=True)
        out[f"chua_{T_end*1e3:.1f}ms"] = dict(N=g.N, iters=None, conv=False, note="diverged")
        continue
    t1 = time.time()
    Xs, its = solve_sequential(cc, g, x0, tol=SPICE)
    err = np.max(np.abs(r.X[0]-Xs)) if r.converged else float('nan')
    print(f"chua T={T_end*1e3:.1f}ms N={g.N}: iters {r.iters} conv {r.converged} {t1-t0:.1f}s | err {err:.1e} | seq {its.sum()}", flush=True)
    out[f"chua_{T_end*1e3:.1f}ms"] = dict(N=g.N, iters=r.iters, conv=r.converged, max_diff_vs_seq=float(err))
json.dump(out, open("results_limits.json","w"), indent=1)
